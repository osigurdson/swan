/* sw_dock: a window at an edge or in a corner of the screen, by the
 * wlr-layer-shell protocol. swan.c reaches the rest through struct docking, so
 * that apps which never dock don't link it.
 *
 * It has a registry of its own, for the protocol and the monitors. When its
 * monitor goes, the compositor closes the window for good, so a new one is made
 * once there is a monitor for it. */
#define _GNU_SOURCE
#include "window.h"
#include "wlr-layer-shell-unstable-v1-client-protocol.h"
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wayland-client.h>

/* As in shot.c: GCC guesses what a pointer calls, and would then link it. */
#if defined(__GNUC__) && !defined(__clang__)
#define DOCK_OPTIONAL __attribute__((noipa))
#else
#define DOCK_OPTIONAL
#endif

enum {
    /* The size of an edge isn't known before the window is there. */
    DOCK_WIDTH = 1280,
    DOCK_HEIGHT = 720,
    /* Before another try, in ms. It doubles while the window is closed as
     * soon as it opens. */
    DOCK_AGAIN = 100,
    DOCK_AGAIN_MOST = 10000,
    DOCK_SETTLED = 1000,
};

struct dock_monitor {
    struct dock_monitor *next;
    struct app_run *run;
    struct wl_output *output;
    uint32_t global;
    char name[64];
};

/* What the compositor was last asked for. */
struct dock_request {
    int width, height, space;
    bool typing;
};

struct dock {
    sw_dock_place edge;
    struct wl_registry *registry;
    struct zwlr_layer_shell_v1 *shell;
    struct dock_monitor *monitors;
    const char *wanted; /* SWAN_MONITOR, or NULL */
    struct dock_request sent;
    bool told;   /* that it waits, or can't dock */
    int timer;   /* opens the window, or 0 */
    bool afresh; /* it is to dock somewhere else, or for the first time */
    int64_t open_at, opened, delay; /* in ms */
};

/* Edges. */

static bool dock_across(const struct dock *d) {
    return d->edge == SW_DOCK_TOP || d->edge == SW_DOCK_BOTTOM;
}

static bool dock_down(const struct dock *d) {
    return d->edge == SW_DOCK_LEFT || d->edge == SW_DOCK_RIGHT;
}

/* The size to ask for, and the space that other windows leave. */
static struct dock_request dock_wants(const struct window *win) {
    const struct dock *d = win->run->dock;
    const sw_app *app = win->run->app;
    struct dock_request want = {
        .width = win->want_width,
        .height = win->want_height,
        .typing = win->ui.has_inputs,
    };

    if (dock_across(d)) {
        want.space = want.height;
        want.width = app->width; /* 0 for all of it */
    } else if (dock_down(d)) {
        want.space = want.width;
        want.height = app->height;
    }
    return want;
}

static uint32_t dock_anchor(const struct dock *d, const sw_app *app) {
    enum {
        TOP = ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP,
        BOTTOM = ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM,
        LEFT = ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT,
        RIGHT = ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT,
    };
    static const unsigned char anchors[] = {
        [SW_DOCK_TOP] = TOP,
        [SW_DOCK_BOTTOM] = BOTTOM,
        [SW_DOCK_LEFT] = LEFT,
        [SW_DOCK_RIGHT] = RIGHT,
        [SW_DOCK_TOP_LEFT] = TOP | LEFT,
        [SW_DOCK_TOP_RIGHT] = TOP | RIGHT,
        [SW_DOCK_BOTTOM_LEFT] = BOTTOM | LEFT,
        [SW_DOCK_BOTTOM_RIGHT] = BOTTOM | RIGHT,
    };
    uint32_t anchor = anchors[d->edge];

    if (dock_across(d) && !app->width)
        anchor |= LEFT | RIGHT;
    if (dock_down(d) && !app->height)
        anchor |= TOP | BOTTOM;
    return anchor;
}

/* It counts from the next commit. */
static void dock_ask(struct window *win, struct dock_request want) {
    /* From version 4 a click can give it the keyboard. Before, it would
     * have it all the time or not at all. */
    bool typing =
        want.typing && zwlr_layer_surface_v1_get_version(win->layer) >= 4;

    zwlr_layer_surface_v1_set_size(win->layer, (uint32_t)want.width,
                                   (uint32_t)want.height);
    zwlr_layer_surface_v1_set_exclusive_zone(win->layer, want.space);
    zwlr_layer_surface_v1_set_keyboard_interactivity(
        win->layer, typing
                        ? ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_ON_DEMAND
                        : ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_NONE);
    win->run->dock->sent = want;
}

/* Opening. */

/* Fit the content again, as for a new window. */
static void dock_fit(struct window *win) {
    const struct dock *d = win->run->dock;
    const sw_app *app = win->run->app;
    sw_ui *ui = &win->ui;

    ui->fitted_width = ui->fitted_height = 0;
    ui->max_width = ui->max_height = 0;
    ui->width = app->width || !dock_across(d) ? app->width : DOCK_WIDTH;
    ui->height = app->height || !dock_down(d) ? app->height : DOCK_HEIGHT;
}

static bool dock_open_now(sw_io *io, void *data) {
    struct app_run *run = data;
    struct window *win = &run->window;
    struct dock *d = run->dock;

    if (io_now() < d->open_at)
        return false;
    sw_io_cancel(io, d->timer);
    d->timer = 0;
    if (d->afresh) {
        d->afresh = false;
        if (win->surface)
            close_window(win);
        dock_fit(win);
        sw__fit(&win->ui);
        win->want_width = win->ui.width;
        win->want_height = win->ui.height;
    }
    if (!win->surface)
        open_window(win);
    return false;
}

/* Later, as this may be in the middle of an event, or of draw. */
static void dock_open_in(struct app_run *run, int64_t ms) {
    struct dock *d = run->dock;

    d->open_at = io_now() + ms;
    if (!d->timer)
        d->timer = sw_io_every(&run->io, DOCK_AGAIN / 2, dock_open_now);
}

static void dock_configure(void *data, struct zwlr_layer_surface_v1 *layer,
                           uint32_t serial, uint32_t width, uint32_t height) {
    struct window *win = data;
    int w = width ? (int)width : win->want_width;
    int h = height ? (int)height : win->want_height;

    zwlr_layer_surface_v1_ack_configure(layer, serial);
    /* Text can wrap in fewer lines now, or in more. */
    if (w != win->ui.width)
        win->rescaled = true;
    win->ui.width = w;
    win->ui.height = h;
    win->configured = true;
    request_redraw(win, CAUSE_CONFIGURE);
}

static void dock_closed(void *data, struct zwlr_layer_surface_v1 *layer) {
    struct window *win = data;
    struct dock *d = win->run->dock;

    (void)layer;
    close_window(win);
    if (io_now() - d->opened > DOCK_SETTLED)
        d->delay = DOCK_AGAIN;
    else if (d->delay < DOCK_AGAIN_MOST)
        d->delay *= 2;
    dock_open_in(win->run, d->delay);
}

static const struct zwlr_layer_surface_v1_listener dock_listener = {
    .configure = dock_configure,
    .closed = dock_closed,
};

/* Monitors. */

/* A monitor with a name that is waited for, or any if none is. */
static struct dock_monitor *dock_monitor(const struct dock *d) {
    struct dock_monitor *m = d->monitors;

    while (m && d->wanted && strcmp(m->name, d->wanted) != 0)
        m = m->next;
    return m;
}

static void output_geometry(void *data, struct wl_output *output, int32_t x,
                            int32_t y, int32_t width, int32_t height,
                            int32_t subpixel, const char *make,
                            const char *model, int32_t transform) {
    (void)data;
    (void)output;
    (void)x;
    (void)y;
    (void)width;
    (void)height;
    (void)subpixel;
    (void)make;
    (void)model;
    (void)transform;
}

static void output_mode(void *data, struct wl_output *output, uint32_t flags,
                        int32_t width, int32_t height, int32_t refresh) {
    (void)data;
    (void)output;
    (void)flags;
    (void)width;
    (void)height;
    (void)refresh;
}

static void output_scale(void *data, struct wl_output *output, int32_t scale) {
    (void)data;
    (void)output;
    (void)scale;
}

static void output_name(void *data, struct wl_output *output,
                        const char *name) {
    struct dock_monitor *m = data;

    (void)output;
    snprintf(m->name, sizeof m->name, "%s", name);
}

static void output_description(void *data, struct wl_output *output,
                               const char *description) {
    (void)data;
    (void)output;
    (void)description;
}

/* All that there is to know about it has come. */
static void output_done(void *data, struct wl_output *output) {
    struct dock_monitor *m = data;

    (void)output;
    if (!m->run->window.surface && !m->run->dock->timer)
        dock_open_in(m->run, 0);
}

static const struct wl_output_listener output_listener = {
    .geometry = output_geometry,
    .mode = output_mode,
    .done = output_done,
    .scale = output_scale,
    .name = output_name,
    .description = output_description,
};

static void dock_global(void *data, struct wl_registry *registry, uint32_t name,
                        const char *interface, uint32_t version) {
    struct app_run *run = data;
    struct dock *d = run->dock;

    if (!strcmp(interface, zwlr_layer_shell_v1_interface.name)) {
        d->shell =
            wl_registry_bind(registry, name, &zwlr_layer_shell_v1_interface,
                             version < 4 ? version : 4);
    } else if (!strcmp(interface, wl_output_interface.name) && version >= 2) {
        struct dock_monitor *m = calloc(1, sizeof *m);
        if (!m)
            return;
        *m = (struct dock_monitor){ .next = d->monitors,
                                    .run = run,
                                    .global = name };
        /* Version 4 has their names. */
        m->output = wl_registry_bind(registry, name, &wl_output_interface,
                                     version < 4 ? version : 4);
        wl_output_add_listener(m->output, &output_listener, m);
        d->monitors = m;
    }
}

static void dock_forget(struct dock_monitor **at) {
    struct dock_monitor *m = *at;

    *at = m->next;
    if (wl_output_get_version(m->output) >= 3)
        wl_output_release(m->output);
    else
        wl_output_destroy(m->output);
    free(m);
}

static void dock_global_remove(void *data, struct wl_registry *registry,
                               uint32_t name) {
    struct app_run *run = data;
    struct dock_monitor **at = &run->dock->monitors;

    (void)registry;
    while (*at && (*at)->global != name)
        at = &(*at)->next;
    if (*at)
        dock_forget(at);
}

static const struct wl_registry_listener dock_registry_listener = {
    .global = dock_global,
    .global_remove = dock_global_remove,
};

/* For swan.c. */

static void dock_connect(struct app_run *run) {
    struct dock *d = run->dock;
    struct wl_display *display = run->shared.display;

    d->registry = wl_display_get_registry(display);
    wl_registry_add_listener(d->registry, &dock_registry_listener, run);
    /* One roundtrip for the globals, one for the names of the monitors. */
    wl_display_roundtrip(display);
    wl_display_roundtrip(display);
}

DOCK_OPTIONAL static bool dock_waits(struct app_run *run) {
    struct dock *d = run->dock;

    if (!d->registry)
        dock_connect(run);
    if (!d->shell || dock_monitor(d))
        return false;
    if (d->wanted && !d->told)
        fprintf(stderr, "swan: waiting for SWAN_MONITOR=%s\n", d->wanted);
    d->told = true;
    return true;
}

DOCK_OPTIONAL static bool dock_open(struct window *win) {
    struct app_run *run = win->run;
    struct dock *d = run->dock;

    if (!d->shell) {
        if (!d->told)
            fprintf(stderr, "swan: this compositor has no wlr-layer-shell, so "
                            "sw_dock opens an ordinary window\n");
        d->told = true;
        return false;
    }
    /* Without a name, the compositor chooses the monitor. */
    win->layer = zwlr_layer_shell_v1_get_layer_surface(
        d->shell, win->surface, d->wanted ? dock_monitor(d)->output : NULL,
        ZWLR_LAYER_SHELL_V1_LAYER_TOP, win->ui.name);
    zwlr_layer_surface_v1_add_listener(win->layer, &dock_listener, win);
    zwlr_layer_surface_v1_set_anchor(win->layer, dock_anchor(d, run->app));
    dock_ask(win, dock_wants(win));
    d->opened = io_now();
    return true;
}

/* The content can have been fitted again, or have a text field now. */
DOCK_OPTIONAL static void dock_drawn(struct window *win) {
    struct dock_request want = dock_wants(win);
    const struct dock_request *sent = &win->run->dock->sent;

    if (want.width != sent->width || want.height != sent->height ||
        want.space != sent->space || want.typing != sent->typing)
        dock_ask(win, want);
}

DOCK_OPTIONAL static void dock_close(struct window *win) {
    zwlr_layer_surface_v1_destroy(win->layer);
}

DOCK_OPTIONAL static void dock_end(struct app_run *run) {
    struct dock *d = run->dock;

    while (d->monitors)
        dock_forget(&d->monitors);
    if (d->shell) {
        if (zwlr_layer_shell_v1_get_version(d->shell) >= 3)
            zwlr_layer_shell_v1_destroy(d->shell);
        else
            wl_proxy_destroy((struct wl_proxy *)d->shell);
    }
    if (d->registry)
        wl_registry_destroy(d->registry);
    free(d);
}

static const struct docking docking = {
    .waits = dock_waits,
    .open = dock_open,
    .drawn = dock_drawn,
    .close = dock_close,
    .end = dock_end,
};

void sw_dock(sw_io *io, sw_dock_place edge) {
    struct app_run *run =
        (struct app_run *)((char *)io->loop - offsetof(struct app_run, loop));

    if (edge < SW_DOCK_TOP || edge > SW_DOCK_BOTTOM_RIGHT) {
        fprintf(stderr,
                "swan: sw_dock: %d is no place for a window; use SW_DOCK_TOP "
                "or another sw_dock_place\n",
                (int)edge);
        return;
    }
    if (!run->dock) {
        const char *wanted = getenv("SWAN_MONITOR");
        run->dock = calloc(1, sizeof *run->dock);
        if (!run->dock)
            return;
        run->dock->wanted = wanted && *wanted ? wanted : NULL;
        run->dock->delay = DOCK_AGAIN;
        run->docking = &docking;
    }
    struct dock *d = run->dock;
    if (d->edge == edge)
        return;
    d->edge = edge;
    run->size_file = NULL; /* the edge says how large it is */
    if (run->started) {
        d->afresh = true;
        dock_open_in(run, 0);
    } else {
        /* In start, or for a screenshot. What fits comes next. */
        dock_fit(&run->window);
    }
}
