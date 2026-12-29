/* Child surfaces, for shaders. They are synchronized, so they change with the
 * window's own commit, and show through holes the window leaves for them. Input
 * stays with the window. Only apps that call sw_surface_with link this. */
#include "ui.h"
#include "viewporter-client-protocol.h"
#include <stdlib.h>
#include <wayland-client.h>

struct child_surface {
    sw_surface target;
    struct wl_subsurface *sub;
    struct wp_viewport *viewport;
    struct child_surface *next;
    struct surface_place at; /* as last committed */
};

struct surface_pool {
    const sw_surface_backend *backend;
    struct wl_subcompositor *manager;
    struct child_surface *first, **cursor;
    void (*also)(sw_ui *, bool closing); /* what else runs with this */
};

static void child_destroy(struct child_surface *child) {
    if (child->target.release)
        child->target.release(&child->target);
    if (child->viewport)
        wp_viewport_destroy(child->viewport);
    if (child->sub)
        wl_subsurface_destroy(child->sub);
    if (child->target.surface)
        wl_surface_destroy(child->target.surface);
    free(child);
}

static struct child_surface *child_create(sw_ui *ui) {
    struct ui_shared *shared = ui->shared;
    struct wl_surface *parent = ui->host.parent;
    struct child_surface *child = calloc(1, sizeof *child);
    if (!child)
        return NULL;
    child->target.display = shared->display;
    struct wl_surface *surface =
        wl_compositor_create_surface(shared->compositor);
    if (!surface)
        goto fail;
    child->target.surface = surface;
    child->sub =
        wl_subcompositor_get_subsurface(ui->surfaces->manager, surface, parent);
    if (!child->sub)
        goto fail;
    wl_subsurface_place_below(child->sub, parent);
    child->viewport = wp_viewporter_get_viewport(shared->viewporter, surface);
    if (!child->viewport)
        goto fail;
    struct wl_region *empty_input =
        wl_compositor_create_region(shared->compositor);
    if (!empty_input)
        goto fail;
    wl_surface_set_input_region(surface, empty_input);
    wl_region_destroy(empty_input);
    return child;
fail:
    child_destroy(child);
    return NULL;
}

/* Show part of the buffer, or with an empty crop hide the surface: one pixel
 * behind the window's opaque padding. Keeping it avoids setting it up again
 * each time it scrolls into view. */
static void child_move(sw_ui *ui, struct child_surface *child,
                       const struct surface_place *at) {
    struct rect c = at->crop, b = at->box, px = { 0, 0, 1, 1 };
    unsigned scale = ui->scale120;
    if (c.w > 0 && c.h > 0) {
        px.x = scale_length(c.x, scale) - scale_length(b.x, scale);
        px.w = scale_length(c.x + c.w, scale) - scale_length(c.x, scale);
        px.y = scale_length(c.y - b.y, scale);
        px.h = scale_length(c.h, scale);
        /* Rounding must not leave the buffer: that's a protocol error. */
        if (px.x + px.w > at->width)
            px.w = at->width - px.x;
        if (px.y + px.h > at->height)
            px.h = at->height - px.y;
    } else {
        c = (struct rect){ 0, 0, 1, 1 };
    }
    wl_subsurface_set_position(child->sub, c.x, c.y + ui->host.top);
    wp_viewport_set_source(child->viewport, wl_fixed_from_int(px.x),
                           wl_fixed_from_int(px.y), wl_fixed_from_int(px.w),
                           wl_fixed_from_int(px.h));
    wp_viewport_set_destination(child->viewport, c.w, c.h);
    child->at = *at;
}

static bool same_rect(struct rect a, struct rect b) {
    return a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h;
}

static bool child_present(sw_ui *ui, const struct surface_place *at,
                          const void *data, size_t bytes) {
    struct surface_pool *pool = ui->surfaces;
    struct child_surface *child = *pool->cursor;
    bool shown = at->crop.w > 0 && at->crop.h > 0;
    /* One pixel of it would show through this window, so do without. */
    if (!shown && ui_see_through(ui))
        return false;
    if (!child) {
        child = child_create(ui);
        if (!child)
            return false;
        *pool->cursor = child;
    }
    pool->cursor = &child->next;
    struct surface_place hidden = { 0 };
    if (!shown) {
        if (child->at.crop.w) {
            child_move(ui, child, &hidden);
            wl_surface_commit(child->target.surface);
        }
        return false;
    }
    bool moved = !same_rect(child->at.box, at->box) ||
                 !same_rect(child->at.crop, at->crop) ||
                 child->at.width != at->width || child->at.height != at->height;
    child->target.width = at->width;
    child->target.height = at->height;
    child->target.background = at->background;
    child->target.seconds = ui->time;
    if (moved)
        child_move(ui, child, at);
    if (!pool->backend->present(&child->target, data, bytes)) {
        pool->cursor = &pool->first;
        while (*pool->cursor != child)
            pool->cursor = &(*pool->cursor)->next;
        *pool->cursor = child->next;
        child_destroy(child);
        return false;
    }
    /* The presenter has nothing to commit if only the position changed. */
    if (moved)
        wl_surface_commit(child->target.surface);
    return true;
}

static void children_update(sw_ui *ui, bool closing) {
    struct surface_pool *pool = ui->surfaces;
    if (pool->also)
        pool->also(ui, closing);
    pool->cursor = &pool->first;
    if (!closing && pool->manager &&
        pool->backend->available(ui->shared->display))
        sw__place_surfaces(ui, child_present);
    while (*pool->cursor) {
        struct child_surface *child = *pool->cursor;
        *pool->cursor = child->next;
        child_destroy(child);
    }
    if (closing) {
        if (pool->manager)
            wl_subcompositor_destroy(pool->manager);
        if (pool->backend->shutdown)
            pool->backend->shutdown();
        free(pool);
        ui->surfaces = NULL;
        ui->update_surfaces = NULL;
    }
}

/* Read through a volatile, so the compiler can't tell what the hook holds.
 * With all of swan in one file it would otherwise call children_update straight
 * from ui.c, and every app would link it. make check looks for that. */
static void (*const volatile update_hook)(sw_ui *, bool) = children_update;

void sw_surface_with(sw_ui *ui, const sw_drawing *drawing,
                     const sw_surface_backend *backend, const sw_style *styles,
                     int count) {
    sw_custom_with(ui, drawing, styles, count);
    sw__default_size(ui, 300, 150); /* as a browser's canvas */
    struct ui_shared *shared = ui->shared;
    if (!backend || !backend->present || !backend->available)
        return;
    if (backend->moves && backend->moves(drawing->data))
        sw__moving_node(ui);
    if (!ui->surfaces) {
        struct surface_pool *pool = calloc(1, sizeof *pool);
        if (!pool)
            return;
        pool->backend = backend;
        pool->also = ui->update_surfaces;
        ui->surfaces = pool;
        ui->update_surfaces = update_hook;
    }
    if (!ui->host.parent || !shared->subcompositor_name ||
        !shared->viewporter || backend != ui->surfaces->backend)
        return;
    if (!ui->surfaces->manager)
        ui->surfaces->manager =
            wl_registry_bind(shared->registry, shared->subcompositor_name,
                             &wl_subcompositor_interface, 1);
    sw__surface_node(ui);
}
