/* Internal: a window and the app it belongs to, as swan.c runs them. */
#ifndef SWAN_WINDOW_H
#define SWAN_WINDOW_H

#include "clipboard.h"
#include "compose.h"
#include "io.h"
#include "titlebar.h"
#include "ui.h"
#include <xkbcommon/xkbcommon.h>

enum { BUFFERS = 2 };

struct buffer {
    struct wl_buffer *wl;
    uint32_t *pixels;
    size_t size;
    int width, height;
    bool busy;
    struct frame_cache cache;
    /* What was in the bottom corners before they were made round. */
    uint32_t *corners;
    int corner; /* their size, or 0 */
};

/* One window, and what is on it. */
struct window {
    struct app_run *run;
    sw_ui ui;
    int want_width, want_height; /* the logical size we ask for */

    /* The rest is for as long as it is open: close_window clears it. */
    struct wl_surface *surface;
    struct wp_viewport *viewport;
    struct wp_fractional_scale_v1 *fractional_scale;
    struct xdg_surface *xdg_surface;
    struct xdg_toplevel *toplevel;
    struct zxdg_toplevel_decoration_v1 *decoration;
    struct zwlr_layer_surface_v1 *layer; /* instead of the last three */

    /* An app with a maximum size has a surface of its own, in the middle of
     * the one that the compositor sees as the window. That one is as large as
     * the compositor wants, but it is a single clear pixel, stretched. */
    struct wl_surface *tile; /* or NULL */
    struct wp_viewport *tile_viewport;
    struct wl_subsurface *in_tile;
    struct buffer tile_pixel;
    int tile_width, tile_height, tile_x, tile_y; /* and where the app is */
    int limited; /* the bar's height + 1, when it was told of the maximum */

    bool client_side, fullscreen, maximized, tiled, sizing;
    int bar, pending_width, pending_height, click_x;
    uint32_t edge, last_click;
    enum title_part title_hover, title_pressed;
    struct buffer buffers[BUFFERS];
    struct buffer *last_commit;

    bool rescaled; /* and not drawn since */
    bool configured;
    bool needs_redraw;
    unsigned causes; /* why, for SWAN_DEBUG */
    /* The compositor's frame callback: drawing waits for it, so frames
     * come at most once per display refresh, and stop while hidden. */
    struct wl_callback *frame;
    /* The button under the pointer, so motion only redraws when it
     * changes. */
    uint64_t hover;
    int64_t last_frame;    /* monotonic ms when the last frame was drawn */
    enum ui_motion motion; /* of what the last frame drew */
};

/* The app while sw_run runs it: what its windows share. There is one window. */
struct app_run {
    const sw_app *app;
    struct io_loop loop;
    sw_io io, app_io; /* our own events, and the app's */
    struct ui_shared shared;
    struct window window;
    bool running;
    bool started; /* the first window has been opened */
    bool debug;   /* SWAN_DEBUG=1 logs each frame and what caused it */

    /* The rest of the Wayland objects are in shared. */
    struct wl_shm *shm;
    struct xdg_wm_base *wm_base;
    struct zxdg_decoration_manager_v1 *manager;
    struct wp_fractional_scale_manager_v1 *scale_manager;
    struct wp_cursor_shape_manager_v1 *cursor_manager;

    /* From sw_dock, or NULL: what a docked window does differently. */
    const struct docking *docking;
    struct dock *dock;

    /* Input. Events after these two entered are for the same window. */
    struct window *pointer_on, *keyboard_on; /* or NULL */
    struct wl_seat *seat;
    struct wl_pointer *pointer;
    struct wp_cursor_shape_device_v1 *cursor_device;
    uint32_t enter_serial;
    int notches[2];  /* across and down, of the wheel, for the axis event that
                        follows */
    int64_t drag_at; /* when to select more, past the edge of a text */
    size_t drag_cursor;
    struct wl_keyboard *keyboard;
    struct xkb_state *keys;
    struct compose compose;
    bool keyboard_available;
    int repeat_rate, repeat_delay;
    xkb_keycode_t repeat_key;
    int64_t repeat_at, blink_at;
    struct clipboard clipboard;

    /* SWAN_SIZE_FILE, set by swan run --watch: the window's size is kept
     * there, so a restarted app opens at the size the user last gave it. */
    const char *size_file;
    int saved_width, saved_height;

    /* Following the desktop's theme: a read of the descriptor that tells of
     * changes, and when to look at them, or 0. */
    int theme_read;
    int64_t theme_at, theme_by;
    char theme_events[4096];

    bool stepping;  /* app.step has more to do */
    bool stepped;   /* and its last call moved something */
    double step_at; /* monotonic seconds of the next step */
};

/* In dock.c, which only apps that call sw_dock link. */
struct docking {
    /* Is there nowhere to open the window yet? Then dock.c does it later. */
    bool (*waits)(struct app_run *run);
    /* Make the new surface a dock. False if it must be an ordinary window. */
    bool (*open)(struct window *win);
    /* After a frame is drawn, before its commit. */
    void (*drawn)(struct window *win);
    void (*close)(struct window *win);
    void (*end)(struct app_run *run);
};

enum {
    CAUSE_CONFIGURE = 1,
    CAUSE_POINTER = 2,
    CAUSE_BUTTON = 4,
    CAUSE_EVENT = 8,
    CAUSE_ACTION = 16,
    CAUSE_KEY = 32,
    CAUSE_STEP = 64,
    CAUSE_MOTION = 128, /* a drawing that moves by itself */
    CAUSE_THEME = 256,
};

static inline void request_redraw(struct window *win, unsigned cause) {
    win->needs_redraw = true;
    win->causes |= cause;
}

void open_window(struct window *win);
/* Take the window down, but not what the app shows in it: ui stays as it is. */
void close_window(struct window *win);

#endif
