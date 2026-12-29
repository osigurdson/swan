/* What a bar shows of the desktop: its workspaces, and the title of the active
 * window. Only apps that ask link this, and only they are told about other
 * windows by the compositor.
 *
 * The events come on the window's own connection. The compositor sends several
 * for one change and then done, so callers see what was true at the last done.
 */
#define _GNU_SOURCE
#include "ext-workspace-v1-client-protocol.h"
#include "ui.h"
#include "wlr-foreign-toplevel-management-unstable-v1-client-protocol.h"
#include <stdlib.h>
#include <string.h>
#include <wayland-client.h>

enum { DIMENSIONS = 4 };

struct desk_space {
    struct desktop *desktop;
    struct ext_workspace_handle_v1 *handle;
    struct desk_space *next;
    uint64_t id;
    char *name;
    uint32_t state;
    /* Its place among the others, one number for each dimension, then 0. */
    uint32_t at[DIMENSIONS];
    int dimensions;
};

/* Only kept so that they can be destroyed. */
struct desk_group {
    struct desktop *desktop;
    struct ext_workspace_group_handle_v1 *handle;
    struct desk_group *next;
};

struct desk_window {
    struct desktop *desktop;
    struct zwlr_foreign_toplevel_handle_v1 *handle;
    struct desk_window *next;
    char *title;
    bool active;
};

struct desktop {
    const struct ui_shared *shared;
    bool binding; /* in draw, so what changes is about to be drawn */
    uint64_t last_id;

    struct wl_proxy *spaces;          /* ext_workspace_manager_v1, or NULL */
    bool asked_spaces, asked_windows; /* whether or not they are there */
    struct desk_space *first_space;
    struct desk_group *first_group;
    sw_workspace *list; /* as of the last done, with the names after it */
    int count;

    struct wl_proxy *windows; /* zwlr_foreign_toplevel_manager_v1 */
    struct desk_window *first_window;
    const struct desk_window *current; /* the active one, or NULL */
    char *title;                       /* its title, as of its last done */
};

static void desk_changed(const struct desktop *d) {
    if (!d->binding)
        d->shared->changed(d->shared->app);
}

static void desk_set_text(char **to, const char *text) {
    char *copy = strdup(text);
    if (copy) {
        free(*to);
        *to = copy;
    }
}

/* Workspaces. */

static void desk_free_space(struct desk_space *s) {
    struct desk_space **at = &s->desktop->first_space;
    while (*at != s)
        at = &(*at)->next;
    *at = s->next;
    ext_workspace_handle_v1_destroy(s->handle);
    free(s->name);
    free(s);
}

static void desk_free_group(struct desk_group *g) {
    struct desk_group **at = &g->desktop->first_group;
    while (*at != g)
        at = &(*at)->next;
    *at = g->next;
    ext_workspace_group_handle_v1_destroy(g->handle);
    free(g);
}

static uint32_t desk_number(const char *name) {
    return *name >= '0' && *name <= '9' ? (uint32_t)strtoul(name, NULL, 10)
                                        : UINT32_MAX;
}

/* By place, then the oldest first. Sway gives no places, nor does Hyprland on a
 * monitor that has a workspace without a number. For those it is the number
 * that the name starts with, and the others go last. */
static int desk_order(const void *a, const void *b) {
    const struct desk_space *x = *(struct desk_space *const *)a;
    const struct desk_space *y = *(struct desk_space *const *)b;
    uint32_t m[DIMENSIONS], n[DIMENSIONS];

    memcpy(m, x->at, sizeof m);
    memcpy(n, y->at, sizeof n);
    if (!x->dimensions)
        m[0] = desk_number(x->name);
    if (!y->dimensions)
        n[0] = desk_number(y->name);
    for (int i = 0; i < DIMENSIONS; i++)
        if (m[i] != n[i])
            return m[i] < n[i] ? -1 : 1;
    return x->id < y->id ? -1 : x->id > y->id;
}

static bool desk_same(const sw_workspace *a, int count, const sw_workspace *b,
                      int other) {
    if (count != other)
        return false;
    for (int i = 0; i < count; i++)
        if (a[i].id != b[i].id || a[i].active != b[i].active ||
            a[i].urgent != b[i].urgent || strcmp(a[i].name, b[i].name))
            return false;
    return true;
}

static void desk_spaces_done(void *data, struct ext_workspace_manager_v1 *m) {
    struct desktop *d = data;
    size_t bytes = 0;
    int all = 0, count = 0;
    (void)m;

    for (struct desk_space *s = d->first_space; s; s = s->next) {
        bytes += sizeof *d->list + strlen(s->name) + 1;
        all++;
    }
    struct desk_space **order = malloc((size_t)all * sizeof *order + 1);
    sw_workspace *list = malloc(bytes + 1);
    if (!order || !list) {
        free(order);
        free(list);
        return;
    }
    for (struct desk_space *s = d->first_space; s; s = s->next)
        if (!(s->state & EXT_WORKSPACE_HANDLE_V1_STATE_HIDDEN))
            order[count++] = s;
    if (count)
        qsort(order, (size_t)count, sizeof *order, desk_order);
    char *text = (char *)(list + count);
    for (int i = 0; i < count; i++) {
        const struct desk_space *s = order[i];
        list[i] = (sw_workspace){
            .id = s->id,
            .name = strcpy(text, s->name),
            .active = s->state & EXT_WORKSPACE_HANDLE_V1_STATE_ACTIVE,
            .urgent = s->state & EXT_WORKSPACE_HANDLE_V1_STATE_URGENT,
        };
        text += strlen(s->name) + 1;
    }
    free(order);
    if (!desk_same(list, count, d->list, d->count))
        desk_changed(d);
    free(d->list);
    d->list = list;
    d->count = count;
}

static void desk_space_id(void *data, struct ext_workspace_handle_v1 *h,
                          const char *id) {
    (void)data;
    (void)h;
    (void)id;
}

static void desk_space_name(void *data, struct ext_workspace_handle_v1 *h,
                            const char *name) {
    (void)h;
    desk_set_text(&((struct desk_space *)data)->name, name);
}

static void desk_space_place(void *data, struct ext_workspace_handle_v1 *h,
                             struct wl_array *place) {
    struct desk_space *s = data;
    uint32_t *n;
    (void)h;
    memset(s->at, 0, sizeof s->at);
    s->dimensions = 0;
    wl_array_for_each(n, place)
        if (s->dimensions < DIMENSIONS)
            s->at[s->dimensions++] = *n;
}

static void desk_space_state(void *data, struct ext_workspace_handle_v1 *h,
                             uint32_t state) {
    (void)h;
    ((struct desk_space *)data)->state = state;
}

static void desk_space_can(void *data, struct ext_workspace_handle_v1 *h,
                           uint32_t what) {
    (void)data;
    (void)h;
    (void)what;
}

static void desk_space_removed(void *data, struct ext_workspace_handle_v1 *h) {
    (void)h;
    desk_free_space(data);
}

static const struct ext_workspace_handle_v1_listener desk_space_listener = {
    .id = desk_space_id,
    .name = desk_space_name,
    .coordinates = desk_space_place,
    .state = desk_space_state,
    .capabilities = desk_space_can,
    .removed = desk_space_removed,
};

static void desk_group_can(void *data, struct ext_workspace_group_handle_v1 *h,
                           uint32_t what) {
    (void)data;
    (void)h;
    (void)what;
}

static void desk_group_output(void *data,
                              struct ext_workspace_group_handle_v1 *h,
                              struct wl_output *output) {
    (void)data;
    (void)h;
    (void)output;
}

static void desk_group_space(void *data,
                             struct ext_workspace_group_handle_v1 *h,
                             struct ext_workspace_handle_v1 *space) {
    (void)data;
    (void)h;
    (void)space;
}

static void desk_group_removed(void *data,
                               struct ext_workspace_group_handle_v1 *h) {
    (void)h;
    desk_free_group(data);
}

static const struct ext_workspace_group_handle_v1_listener
    desk_group_listener = {
        .capabilities = desk_group_can,
        .output_enter = desk_group_output,
        .output_leave = desk_group_output,
        .workspace_enter = desk_group_space,
        .workspace_leave = desk_group_space,
        .removed = desk_group_removed,
    };

static void desk_new_group(void *data, struct ext_workspace_manager_v1 *m,
                           struct ext_workspace_group_handle_v1 *handle) {
    struct desktop *d = data;
    struct desk_group *g = calloc(1, sizeof *g);
    (void)m;
    if (!g) {
        ext_workspace_group_handle_v1_destroy(handle);
        return;
    }
    *g = (struct desk_group){ .desktop = d,
                              .handle = handle,
                              .next = d->first_group };
    d->first_group = g;
    ext_workspace_group_handle_v1_add_listener(handle, &desk_group_listener, g);
}

static void desk_new_space(void *data, struct ext_workspace_manager_v1 *m,
                           struct ext_workspace_handle_v1 *handle) {
    struct desktop *d = data;
    struct desk_space *s = calloc(1, sizeof *s);
    char *name = strdup("");
    (void)m;
    if (!s || !name) {
        free(s);
        free(name);
        ext_workspace_handle_v1_destroy(handle);
        return;
    }
    *s = (struct desk_space){ .desktop = d,
                              .handle = handle,
                              .next = d->first_space,
                              .id = ++d->last_id,
                              .name = name };
    d->first_space = s;
    ext_workspace_handle_v1_add_listener(handle, &desk_space_listener, s);
}

static void desk_close_spaces(struct desktop *d) {
    while (d->first_space)
        desk_free_space(d->first_space);
    while (d->first_group)
        desk_free_group(d->first_group);
    if (d->spaces)
        wl_proxy_destroy(d->spaces);
    d->spaces = NULL;
    free(d->list);
    d->list = NULL;
    d->count = 0;
}

static void desk_spaces_finished(void *data,
                                 struct ext_workspace_manager_v1 *m) {
    struct desktop *d = data;
    (void)m;
    desk_close_spaces(d);
    desk_changed(d);
}

static const struct ext_workspace_manager_v1_listener desk_spaces_listener = {
    .workspace_group = desk_new_group,
    .workspace = desk_new_space,
    .done = desk_spaces_done,
    .finished = desk_spaces_finished,
};

/* Windows. */

/* w is active, or NULL if none is. */
static void desk_set_current(struct desktop *d, const struct desk_window *w) {
    const char *title = w && w->title ? w->title : "";
    d->current = w;
    if (strcmp(d->title ? d->title : "", title)) {
        desk_set_text(&d->title, title);
        desk_changed(d);
    }
}

static void desk_free_window(struct desk_window *w) {
    struct desk_window **at = &w->desktop->first_window;
    while (*at != w)
        at = &(*at)->next;
    *at = w->next;
    zwlr_foreign_toplevel_handle_v1_destroy(w->handle);
    free(w->title);
    free(w);
}

static void desk_window_title(void *data,
                              struct zwlr_foreign_toplevel_handle_v1 *h,
                              const char *title) {
    (void)h;
    desk_set_text(&((struct desk_window *)data)->title, title);
}

static void desk_window_app(void *data,
                            struct zwlr_foreign_toplevel_handle_v1 *h,
                            const char *app) {
    (void)data;
    (void)h;
    (void)app;
}

static void desk_window_output(void *data,
                               struct zwlr_foreign_toplevel_handle_v1 *h,
                               struct wl_output *output) {
    (void)data;
    (void)h;
    (void)output;
}

static void desk_window_state(void *data,
                              struct zwlr_foreign_toplevel_handle_v1 *h,
                              struct wl_array *states) {
    struct desk_window *w = data;
    uint32_t *state;
    (void)h;
    w->active = false;
    wl_array_for_each(state, states)
        if (*state == ZWLR_FOREIGN_TOPLEVEL_HANDLE_V1_STATE_ACTIVATED)
            w->active = true;
}

static void desk_window_done(void *data,
                             struct zwlr_foreign_toplevel_handle_v1 *h) {
    struct desk_window *w = data;
    (void)h;
    /* The next window can become active before this one stops being. */
    if (w->active || w->desktop->current == w)
        desk_set_current(w->desktop, w->active ? w : NULL);
}

static void desk_window_closed(void *data,
                               struct zwlr_foreign_toplevel_handle_v1 *h) {
    struct desk_window *w = data;
    (void)h;
    if (w->desktop->current == w)
        desk_set_current(w->desktop, NULL);
    desk_free_window(w);
}

static void desk_window_parent(void *data,
                               struct zwlr_foreign_toplevel_handle_v1 *h,
                               struct zwlr_foreign_toplevel_handle_v1 *parent) {
    (void)data;
    (void)h;
    (void)parent;
}

static const struct zwlr_foreign_toplevel_handle_v1_listener
    desk_window_listener = {
        .title = desk_window_title,
        .app_id = desk_window_app,
        .output_enter = desk_window_output,
        .output_leave = desk_window_output,
        .state = desk_window_state,
        .done = desk_window_done,
        .closed = desk_window_closed,
        .parent = desk_window_parent,
    };

static void desk_new_window(void *data,
                            struct zwlr_foreign_toplevel_manager_v1 *m,
                            struct zwlr_foreign_toplevel_handle_v1 *handle) {
    struct desktop *d = data;
    struct desk_window *w = calloc(1, sizeof *w);
    (void)m;
    if (!w) {
        zwlr_foreign_toplevel_handle_v1_destroy(handle);
        return;
    }
    *w = (struct desk_window){ .desktop = d,
                               .handle = handle,
                               .next = d->first_window };
    d->first_window = w;
    zwlr_foreign_toplevel_handle_v1_add_listener(handle, &desk_window_listener,
                                                 w);
}

static void desk_close_windows(struct desktop *d) {
    desk_set_current(d, NULL);
    while (d->first_window)
        desk_free_window(d->first_window);
    if (d->windows)
        wl_proxy_destroy(d->windows);
    d->windows = NULL;
}

static void desk_windows_finished(void *data,
                                  struct zwlr_foreign_toplevel_manager_v1 *m) {
    (void)m;
    desk_close_windows(data);
}

static const struct zwlr_foreign_toplevel_manager_v1_listener
    desk_windows_listener = {
        .toplevel = desk_new_window,
        .finished = desk_windows_finished,
    };

/* Connecting. */

struct desk_find {
    const char *interface;
    uint32_t name, version;
};

static void desk_global(void *data, struct wl_registry *registry, uint32_t name,
                        const char *interface, uint32_t version) {
    struct desk_find *find = data;
    (void)registry;
    if (!strcmp(interface, find->interface)) {
        find->name = name;
        find->version = version;
    }
}

static void desk_global_remove(void *data, struct wl_registry *registry,
                               uint32_t name) {
    (void)data;
    (void)registry;
    (void)name;
}

static const struct wl_registry_listener desk_registry_listener = {
    .global = desk_global,
    .global_remove = desk_global_remove,
};

static void desk_close(struct ui_shared *shared) {
    struct desktop *d = shared->desktop;
    desk_close_spaces(d);
    desk_close_windows(d);
    free(d->title);
    free(d);
    shared->desktop = NULL;
}

/* Read through a volatile, as in surface.c, so that apps which never ask don't
 * link this. */
static void (*const volatile desk_close_hook)(struct ui_shared *) = desk_close;

static struct desktop *desk_open(sw_ui *ui) {
    struct ui_shared *shared = ui->shared;
    if (!shared || !shared->display)
        return NULL;
    if (!shared->desktop) {
        shared->desktop = calloc(1, sizeof *shared->desktop);
        if (shared->desktop) {
            shared->desktop->shared = shared;
            shared->close_desktop = desk_close_hook;
        }
    }
    return shared->desktop;
}

static void desk_use_queue(struct desktop *d, struct wl_event_queue *queue) {
    if (d->spaces)
        wl_proxy_set_queue(d->spaces, queue);
    for (struct desk_space *s = d->first_space; s; s = s->next)
        wl_proxy_set_queue((struct wl_proxy *)s->handle, queue);
    for (struct desk_group *g = d->first_group; g; g = g->next)
        wl_proxy_set_queue((struct wl_proxy *)g->handle, queue);
    if (d->windows)
        wl_proxy_set_queue(d->windows, queue);
    for (struct desk_window *w = d->first_window; w; w = w->next)
        wl_proxy_set_queue((struct wl_proxy *)w->handle, queue);
}

/* Bind one of the managers, and wait for what it has to say so that the first
 * frame is right. This runs in draw, when the window's own events mustn't be
 * handled, so it waits on a queue of its own. Afterwards that queue is empty
 * and everything moves to the window's. */
static void desk_bind(struct desktop *d, struct wl_proxy **manager,
                      const struct wl_interface *interface, uint32_t version,
                      const void *listener) {
    struct wl_display *display = d->shared->display;
    struct desk_find find = { .interface = interface->name };
    struct wl_event_queue *queue = wl_display_create_queue(display);
    struct wl_display *wrapper = wl_proxy_create_wrapper(display);
    struct wl_registry *registry = NULL;

    if (queue && wrapper) {
        wl_proxy_set_queue((struct wl_proxy *)wrapper, queue);
        registry = wl_display_get_registry(wrapper);
    }
    if (registry) {
        wl_registry_add_listener(registry, &desk_registry_listener, &find);
        wl_display_roundtrip_queue(display, queue);
    }
    if (find.version)
        *manager =
            wl_registry_bind(registry, find.name, interface,
                             find.version < version ? find.version : version);
    if (*manager) {
        wl_proxy_add_listener(*manager, (void (**)(void))listener, d);
        d->binding = true;
        wl_display_roundtrip_queue(display, queue);
        d->binding = false;
        desk_use_queue(d, NULL);
    }
    if (registry)
        wl_registry_destroy(registry);
    if (wrapper)
        wl_proxy_wrapper_destroy(wrapper);
    if (queue)
        wl_event_queue_destroy(queue);
}

int sw_workspaces(sw_ui *ui, const sw_workspace **list) {
    struct desktop *d = desk_open(ui);
    *list = NULL;
    if (d && !d->asked_spaces) {
        d->asked_spaces = true;
        desk_bind(d, &d->spaces, &ext_workspace_manager_v1_interface, 1,
                  &desk_spaces_listener);
    }
    if (!d || !d->spaces)
        return -1;
    *list = d->list;
    return d->count;
}

void sw_go_to_workspace(sw_ui *ui, uint64_t id) {
    struct desktop *d = ui->shared ? ui->shared->desktop : NULL;
    for (struct desk_space *s = d ? d->first_space : NULL; s; s = s->next) {
        if (s->id == id) {
            ext_workspace_handle_v1_activate(s->handle);
            ext_workspace_manager_v1_commit(
                (struct ext_workspace_manager_v1 *)d->spaces);
            return;
        }
    }
}

const char *sw_active_title(sw_ui *ui) {
    struct desktop *d = desk_open(ui);
    if (d && !d->asked_windows) {
        d->asked_windows = true;
        desk_bind(d, &d->windows, &zwlr_foreign_toplevel_manager_v1_interface,
                  3, &desk_windows_listener);
    }
    return d && d->title ? d->title : "";
}
