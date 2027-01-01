/* swan: one window (xdg-shell, or a dock from dock.c) drawn into wl_shm, input,
 * and the event loop. The frame (widgets, layout, painting) lives in ui.c, and
 * the io_uring that everything waits on lives in io.c.
 *
 * Only the functions declared in swan.h are exported; the Makefile hides the
 * rest of the library's symbols. */
#define _GNU_SOURCE
#include "swan.h"
#include "cursor-shape-v1-client-protocol.h"
#include "fractional-scale-v1-client-protocol.h"
#include "viewporter-client-protocol.h"
#include "window.h"
#include "xdg-decoration-unstable-v1-client-protocol.h"
#include "xdg-shell-client-protocol.h"
#include <errno.h>
#include <linux/input-event-codes.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
#include <wayland-client.h>

enum {
    /* Unless the app sets max_fps: plenty for panels and small apps, and
     * half the work of following a 60 Hz display. */
    DEFAULT_FPS = 30,
    /* A new theme is several changes to its files. Read it once they have
     * stopped for this long, in ms, but don't wait forever. */
    THEME_SETTLES = 50,
    THEME_LATEST = 500,
};

static void fail(const char *fmt, ...) {
    va_list args;

    fprintf(stderr, "swan: ");
    va_start(args, fmt);
    vfprintf(stderr, fmt, args);
    va_end(args);
    fputc('\n', stderr);
}

static double now_seconds(void) {
    struct timespec ts;

    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

static void log_frame(struct window *win, const struct buffer *buffer) {
    static const char *const names[] = { "configure", "pointer", "button",
                                         "event",     "action",  "key",
                                         "step",      "motion",  "theme" };
    struct timespec wall;

    timespec_get(&wall, TIME_UTC);
    fprintf(stderr, "swan: frame at %lld.%03ld buffer %d of %dx%d because",
            (long long)wall.tv_sec % 100, wall.tv_nsec / 1000000,
            (int)(buffer - win->buffers), buffer->width, buffer->height);
    for (int i = 0; i < 9; i++) {
        if (win->causes & (1u << i)) {
            fprintf(stderr, " %s", names[i]);
        }
    }
    fputc('\n', stderr);
}

/* Buffers. */

static void buffer_release(void *data, struct wl_buffer *wl_buffer) {
    (void)wl_buffer;
    ((struct buffer *)data)->busy = false;
}

static const struct wl_buffer_listener buffer_listener = {
    .release = buffer_release,
};

static void buffer_destroy(struct buffer *buffer) {
    if (buffer->wl) {
        wl_buffer_destroy(buffer->wl);
    }
    if (buffer->pixels) {
        munmap(buffer->pixels, buffer->size);
    }
    free(buffer->cache.nodes);
    free(buffer->corners);
    *buffer = (struct buffer){ 0 };
}

static bool buffer_create(struct window *win, struct buffer *buffer, int width,
                          int height) {
    int stride = width * 4;
    size_t size = (size_t)stride * height;
    int fd = memfd_create("swan-buffer", MFD_CLOEXEC);

    if (fd < 0) {
        fail("memfd_create failed: %s", strerror(errno));
        return false;
    }
    if (ftruncate(fd, (off_t)size) < 0) {
        fail("ftruncate failed: %s", strerror(errno));
        close(fd);
        return false;
    }
    void *pixels = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (pixels == MAP_FAILED) {
        fail("mmap failed: %s", strerror(errno));
        close(fd);
        return false;
    }

    struct wl_shm_pool *pool =
        wl_shm_create_pool(win->run->shm, fd, (int32_t)size);
    buffer->wl = wl_shm_pool_create_buffer(pool, 0, width, height, stride,
                                           WL_SHM_FORMAT_ARGB8888);
    wl_shm_pool_destroy(pool);
    close(fd);

    buffer->pixels = pixels;
    buffer->size = size;
    buffer->width = width;
    buffer->height = height;
    buffer->busy = false;
    wl_buffer_add_listener(buffer->wl, &buffer_listener, buffer);
    return true;
}

static int bar_pixels(const struct window *win) {
    return scale_length(win->bar, win->ui.scale120);
}

static void paint_title(struct window *win, struct buffer *buffer) {
    sw_ui *ui = &win->ui;
    unsigned scale = ui->scale120;
    struct canvas c = {
        .pixels = buffer->pixels,
        .width = buffer->width,
        .height = bar_pixels(win),
    };
    const uint32_t *colors = ui->theme->colors;
    canvas_clear(&c, colors[SW_BASE_200]);
    int left = ui->width - TITLE_HEIGHT;
    if (title_hit(ui->width, left, -1) != TITLE_CLOSE)
        return;
    bool hot = win->title_hover == TITLE_CLOSE;
    struct rect button =
        scale_rect((struct rect){ left + 4, 4, 24, 24 }, scale);
    canvas_fill_rounded(&c, button, (float)button.w / 2,
                        colors[hot ? SW_ERROR : SW_BASE_300]);
    uint32_t ink = colors[hot ? SW_ERROR_CONTENT : SW_BASE_CONTENT];
    float x = (float)button.x + (float)button.w / 2;
    float y = (float)button.y + (float)button.h / 2;
    float r = 4 * (float)scale / 120;
    canvas_line(&c, x - r, y - r, x + r, y + r, r / 2, ink);
    canvas_line(&c, x - r, y + r, x + r, y - r, r / 2, ink);
}

/* The size of the window's round corners in the buffer, or 0. Against an edge
 * of the screen or another window they are square. */
static int corner_pixels(const struct window *win, const struct buffer *b) {
    bool apart = win->tile && win->ui.width < win->tile_width &&
                 win->ui.height + win->bar < win->tile_height;
    if (!win->bar || ((win->maximized || win->tiled) && !apart))
        return 0;
    int size = scale_length(TITLE_ROUND, win->ui.scale120);
    int most = (b->width < b->height ? b->width : b->height) / 2;
    return size < most ? size : most;
}

/* Keep what is in the two corners at the bottom, or put it back. */
static void copy_corners(struct buffer *b, bool back) {
    size_t row = (size_t)b->corner * sizeof *b->pixels;
    uint32_t *kept = b->corners;
    for (int y = b->height - b->corner; y < b->height; y++) {
        uint32_t *left = b->pixels + (size_t)y * b->width;
        uint32_t *right = left + b->width - b->corner;
        memcpy(back ? left : kept, back ? kept : left, row);
        kept += b->corner;
        memcpy(back ? right : kept, back ? kept : right, row);
        kept += b->corner;
    }
}

/* Make the window's corners round. The next frame in this buffer may draw only
 * a part of it, so it first needs them as they were. */
static void round_corners(struct window *win, struct buffer *b) {
    int size = corner_pixels(win, b);
    if (size != b->corner) {
        free(b->corners);
        b->corners = size ? malloc(2 * sizeof *b->pixels * size * size) : NULL;
        b->corner = b->corners ? size : 0;
    }
    if (!b->corner)
        return;
    copy_corners(b, false);
    struct canvas c = {
        .pixels = b->pixels,
        .width = b->width,
        .height = b->height,
    };
    canvas_round(&c, canvas_corners((float)size));
}

/* A free buffer of the current size, or NULL if both are with the compositor.
 */
static struct buffer *next_buffer(struct window *win) {
    int width = scale_length(win->ui.width, win->ui.scale120);
    int height =
        scale_length(win->ui.height, win->ui.scale120) + bar_pixels(win);

    if (width < 1) {
        width = 1;
    }
    if (height < 1) {
        height = 1;
    }
    for (int i = 0; i < BUFFERS; i++) {
        struct buffer *buffer = &win->buffers[i];
        if (buffer->busy) {
            continue;
        }
        if (buffer->wl &&
            (buffer->width != width || buffer->height != height)) {
            buffer_destroy(buffer);
        }
        if (!buffer->wl && !buffer_create(win, buffer, width, height)) {
            return NULL;
        }
        return buffer;
    }
    return NULL;
}

/* Frame. */

static void frame_done(void *data, struct wl_callback *callback,
                       uint32_t time) {
    struct window *win = data;

    (void)time;
    wl_callback_destroy(callback);
    win->frame = NULL;
}

static const struct wl_callback_listener frame_listener = {
    .done = frame_done,
};

/* Read a size saved by an earlier run into want_width and want_height. */
static void load_size(struct window *win) {
    FILE *f = win->run->size_file ? fopen(win->run->size_file, "r") : NULL;
    int w, h;

    if (!f) {
        return;
    }
    if (fscanf(f, "%d %d", &w, &h) == 2 && w > 0 && h > 0 && w <= 16384 &&
        h <= 16384) {
        win->want_width = win->run->saved_width = w;
        win->want_height = win->run->saved_height = h;
    }
    fclose(f);
}

static void save_size(struct window *win) {
    if (!win->run->size_file || (win->ui.width == win->run->saved_width &&
                                 win->ui.height == win->run->saved_height)) {
        return;
    }
    FILE *f = fopen(win->run->size_file, "w");
    if (f) {
        fprintf(f, "%d %d\n", win->ui.width, win->ui.height);
        fclose(f);
    }
    win->run->saved_width = win->ui.width;
    win->run->saved_height = win->ui.height;
}

static double step_seconds(const sw_app *app) {
    return 1.0 / (app->steps_per_second > 0 ? app->steps_per_second : 60);
}

/* Do the steps that are due by this frame. One up to half a step early counts,
 * so that frames that come a little unevenly still get the same number. */
static void run_steps(struct app_run *run) {
    if (!run->stepping) {
        return;
    }
    double now = now_seconds(), size = step_seconds(run->app);
    if (now - run->step_at > 0.25) {
        /* It was hidden, or steps are too slow: don't catch up. */
        run->step_at = now;
    }
    bool moved = run->stepped;
    while (run->stepping && run->step_at <= now + size / 2) {
        run->step_at += size;
        run->stepping = run->app->step(run->app->state);
        run->stepped = run->stepping;
        if (run->stepped || moved) {
            moved = true;
            request_redraw(&run->window, CAUSE_STEP);
        }
    }
}

/* Milliseconds until the next frame may be drawn: 0 now, -1 if nothing
 * is waiting to be drawn (or the compositor's frame callback hasn't come). */
static int64_t frame_wait(const struct window *win) {
    const struct app_run *run = win->run;
    bool moving = win->motion == UI_SURFACES_MOVE;
    if (!win->configured || win->frame ||
        (!win->needs_redraw && !run->stepping && !moving)) {
        return -1;
    }
    /* A release event will wake us when drawing can resume. */
    if ((win->needs_redraw || run->stepping) && win->buffers[0].busy &&
        win->buffers[1].busy) {
        return -1;
    }
    int fps = run->app->max_fps > 0 ? run->app->max_fps : DEFAULT_FPS;
    int64_t left = win->last_frame + 1000 / fps - io_now();
    if (!win->needs_redraw && !moving) {
        double due =
            run->step_at - 0.5 * step_seconds(run->app) - now_seconds();
        int64_t ms = (int64_t)ceil(1000 * due);
        left = ms > left ? ms : left;
    }
    return left > 0 ? left : 0;
}

static void update_keyboard(struct window *win);

/* Put the app in the middle of its tile. It counts from the tile's commit, as
 * do the app's pixels, so they change together. */
SMALL static void place_in_tile(struct window *win) {
    struct buffer *pixel = &win->tile_pixel;

    int x = (win->tile_width - win->ui.width) / 2;
    int y = (win->tile_height - win->ui.height - win->bar) / 2;
    /* Sway can lose a shader that moves with the app, until the next frame. */
    if (win->ui.surfaces && (x != win->tile_x || y != win->tile_y))
        request_redraw(win, CAUSE_CONFIGURE);
    win->tile_x = x;
    win->tile_y = y;
    wl_subsurface_set_position(win->in_tile, x, y);
    wp_viewport_set_destination(win->tile_viewport, win->tile_width,
                                win->tile_height);
    /* New memory is zeros, which is clear. */
    if (!pixel->wl && buffer_create(win, pixel, 1, 1))
        wl_surface_attach(win->tile, pixel->wl, 0, 0);
}

/* Show the tile, then tell the compositor of the maximum, so that a floating
 * window stops growing there by itself. In this order, as Hyprland floats a
 * window that says it before it is shown. */
SMALL static void commit_tile(struct window *win) {
    const sw_ui *ui = &win->ui;

    wl_surface_commit(win->tile);
    if (win->limited == win->bar + 1)
        return;
    win->limited = win->bar + 1;
    xdg_toplevel_set_max_size(win->toplevel, ui->max_width,
                              ui->max_height ? ui->max_height + win->bar : 0);
    wl_surface_commit(win->tile);
}

/* Show what was drawn. */
static void commit(struct window *win) {
    wl_surface_commit(win->surface);
    if (win->tile)
        commit_tile(win);
}

/* A transparent window takes the mouse only where it shows something. What is
 * behind it has the rest. It counts from the next commit. */
SMALL static void send_shape(struct window *win) {
    const sw_ui *ui = &win->ui;
    struct wl_region *region = NULL; /* the whole window */

    if (ui->shaped) {
        region = wl_compositor_create_region(win->run->shared.compositor);
        for (int i = 0; i < ui->shape_count; i++) {
            struct rect r = ui->shape[i];
            wl_region_add(region, r.x, r.y, r.w, r.h);
        }
    }
    wl_surface_set_input_region(win->surface, region);
    if (region)
        wl_region_destroy(region);
}

/* Two places call this, and GCC would copy all of it, 5 KB, into both. */
__attribute__((noinline)) static void redraw(struct window *win) {
    if (win->rescaled && !win->maximized && !win->fullscreen &&
        sw__fit_again(&win->ui)) {
        win->want_width = win->tile_width = win->ui.width;
        win->want_height = win->ui.height;
        win->tile_height = win->ui.height + win->bar;
    }
    win->rescaled = false;
    struct buffer *buffer = next_buffer(win);

    if (!buffer) {
        if (win->run->debug) {
            fprintf(stderr, "swan: no free buffer, waiting for a release\n");
        }
        return; /* try again when a buffer is released */
    }
    win->needs_redraw = false;
    unsigned causes = win->causes;
    win->causes = 0;

    int top = bar_pixels(win);
    win->ui.host.top = win->bar;
    int corner = buffer->corner;
    copy_corners(buffer, true);
    ui_render_settled(&win->ui, buffer->pixels + (size_t)top * buffer->width,
                      buffer->width, buffer->height - top, &buffer->cache);
    if (win->ui.views)
        win->hover =
            ui_hover_at(&win->ui, win->ui.pointer_x, win->ui.pointer_y);
    if (top)
        paint_title(win, buffer);
    round_corners(win, buffer);
    corner = corner > buffer->corner ? corner : buffer->corner;
    if (ui_shape(&win->ui))
        send_shape(win);
    update_keyboard(win);
    if (win->layer) {
        win->run->docking->drawn(win);
    }
    if (win->run->debug) {
        unsigned later = win->causes;
        win->causes = causes;
        log_frame(win, buffer);
        win->causes = later;
    }

    /* The app may have changed state that widgets earlier in this frame
     * already drew, so draw once more straight away. */
    if (win->ui.acted) {
        request_redraw(win, CAUSE_ACTION);
    }
    win->motion = ui_motion(&win->ui);
    if (win->motion == UI_CANVAS_MOVES) {
        request_redraw(win, CAUSE_MOTION);
    }
    /* Anything but motion may have given the app something to move. */
    if (win->run->app->step && !win->run->stepping &&
        causes & ~(unsigned)(CAUSE_STEP | CAUSE_MOTION)) {
        win->run->stepping = true;
        win->run->step_at = now_seconds() + step_seconds(win->run->app);
    }

    /* Tell the compositor the buffer's logical size, so it isn't scaled
     * again. Without a viewport, only whole-number scales are possible. */
    if (win->viewport) {
        wp_viewport_set_destination(win->viewport, win->ui.width,
                                    win->ui.height + win->bar);
    } else if (wl_surface_get_version(win->surface) >= 3) {
        wl_surface_set_buffer_scale(win->surface,
                                    (int32_t)(win->ui.scale120 / 120));
    }
    if (win->tile)
        place_in_tile(win);
    wl_surface_attach(win->surface, buffer->wl, 0, 0);
    /* Surface damage is relative to the last commit, not this buffer. */
    if (buffer != win->last_commit) {
        wl_surface_damage_buffer(win->surface, 0, 0, buffer->width,
                                 buffer->height);
    } else {
        if (top)
            wl_surface_damage_buffer(win->surface, 0, 0, buffer->width, top);
        if (corner)
            wl_surface_damage_buffer(win->surface, 0, buffer->height - corner,
                                     buffer->width, corner);
        for (int i = 0; i < buffer->cache.damage_count; i++) {
            struct rect r = buffer->cache.damage[i];
            wl_surface_damage_buffer(win->surface, r.x, r.y + top, r.w, r.h);
        }
    }
    win->last_commit = buffer;
    win->frame = wl_surface_frame(win->surface);
    wl_callback_add_listener(win->frame, &frame_listener, win);
    commit(win);
    buffer->busy = true;
    save_size(win);
}

/* xdg-shell. */

static void wm_base_ping(void *data, struct xdg_wm_base *wm_base,
                         uint32_t serial) {
    (void)data;
    xdg_wm_base_pong(wm_base, serial);
}

static const struct xdg_wm_base_listener wm_base_listener = {
    .ping = wm_base_ping,
};

static void decoration_configure(void *data,
                                 struct zxdg_toplevel_decoration_v1 *decoration,
                                 uint32_t mode) {
    (void)decoration;
    ((struct window *)data)->client_side =
        mode == ZXDG_TOPLEVEL_DECORATION_V1_MODE_CLIENT_SIDE;
}
static const struct zxdg_toplevel_decoration_v1_listener decoration_listener = {
    .configure = decoration_configure,
};

static void refresh_title_pointer(struct window *win);

static void xdg_surface_configure(void *data, struct xdg_surface *xdg_surface,
                                  uint32_t serial) {
    struct window *win = data;

    xdg_surface_ack_configure(xdg_surface, serial);
    /* Decoration and toplevel events belong to the same configure. */
    int bar = win->client_side && !win->fullscreen ? TITLE_HEIGHT : 0;
    if (win->sizing) {
        int w = win->pending_width, h = win->pending_height;
        win->ui.width = w > 0 ? w : win->want_width;
        if (h > 0 && h <= bar)
            bar = 0;
        win->ui.height = h > 0 ? h - bar : win->want_height;
        win->tile_width = win->ui.width;
        win->tile_height = win->ui.height + bar;
        ui_limit(&win->ui);
        win->sizing = false;
    }
    if (bar != win->bar) {
        win->ui.pointer_y += win->bar - bar;
        win->bar = bar;
        win->title_hover = win->title_pressed = TITLE_NONE;
    }
    if (win->ui.pointer_inside)
        refresh_title_pointer(win);
    win->configured = true;
    request_redraw(win, CAUSE_CONFIGURE);
}

static const struct xdg_surface_listener xdg_surface_listener = {
    .configure = xdg_surface_configure,
};

static void toplevel_configure(void *data, struct xdg_toplevel *toplevel,
                               int32_t width, int32_t height,
                               struct wl_array *states) {
    struct window *win = data;

    (void)toplevel;
    if (win->configured && !win->maximized && !win->fullscreen) {
        win->want_width = win->ui.width;
        win->want_height = win->ui.height;
    }
    win->maximized = win->fullscreen = win->tiled = false;
    uint32_t *state;
    wl_array_for_each(state, states) {
        if (*state == XDG_TOPLEVEL_STATE_MAXIMIZED)
            win->maximized = true;
        if (*state == XDG_TOPLEVEL_STATE_FULLSCREEN)
            win->fullscreen = true;
        if (*state >= XDG_TOPLEVEL_STATE_TILED_LEFT &&
            *state <= XDG_TOPLEVEL_STATE_TILED_BOTTOM)
            win->tiled = true;
    }
    win->pending_width = width;
    win->pending_height = height;
    win->sizing = true;
}

static void toplevel_close(void *data, struct xdg_toplevel *toplevel) {
    (void)toplevel;
    ((struct window *)data)->run->running = false;
}

static void toplevel_configure_bounds(void *data, struct xdg_toplevel *toplevel,
                                      int32_t width, int32_t height) {
    (void)data;
    (void)toplevel;
    (void)width;
    (void)height;
}

static void toplevel_wm_capabilities(void *data, struct xdg_toplevel *toplevel,
                                     struct wl_array *capabilities) {
    (void)data;
    (void)toplevel;
    (void)capabilities;
}

static const struct xdg_toplevel_listener toplevel_listener = {
    .configure = toplevel_configure,
    .close = toplevel_close,
    .configure_bounds = toplevel_configure_bounds,
    .wm_capabilities = toplevel_wm_capabilities,
};

/* Pointer. */

/* A surface that input came to: a window, or NULL for one that has gone. */
static struct window *window_of(struct wl_surface *surface) {
    return surface ? wl_surface_get_user_data(surface) : NULL;
}

static uint32_t resize_edge(struct window *win) {
    if (!win->bar || win->maximized)
        return 0;
    int x = win->ui.pointer_x, y = win->ui.pointer_y;
    /* Round corners need more room, or there would be nothing to point at. */
    int side = y < 4 - win->bar || y >= win->ui.height - 4 ? TITLE_ROUND : 4;
    return (x < side                    ? XDG_TOPLEVEL_RESIZE_EDGE_LEFT
            : x >= win->ui.width - side ? XDG_TOPLEVEL_RESIZE_EDGE_RIGHT
                                        : 0) |
           (y < 4 - win->bar          ? XDG_TOPLEVEL_RESIZE_EDGE_TOP
            : y >= win->ui.height - 4 ? XDG_TOPLEVEL_RESIZE_EDGE_BOTTOM
                                      : 0);
}

static void update_pointer(struct window *win, wl_fixed_t x, wl_fixed_t y) {
    if (ui_move(&win->ui, (float)wl_fixed_to_double(x),
                (float)wl_fixed_to_double(y) - (float)win->bar))
        request_redraw(win, CAUSE_POINTER);
    refresh_title_pointer(win);
}

static void refresh_title_pointer(struct window *win) {
    uint32_t edge = resize_edge(win);
    enum title_part part =
        win->bar && !edge
            ? title_hit(win->ui.width, win->ui.pointer_x, win->ui.pointer_y)
            : TITLE_NONE;
    if (part != win->title_hover) {
        win->title_hover = part;
        request_redraw(win, CAUSE_POINTER);
    }
    if (win->run->cursor_device && edge != win->edge) {
        static const uint32_t shapes[] = {
            [0] = WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_DEFAULT,
            [1] = WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_N_RESIZE,
            [2] = WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_S_RESIZE,
            [4] = WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_W_RESIZE,
            [5] = WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_NW_RESIZE,
            [6] = WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_SW_RESIZE,
            [8] = WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_E_RESIZE,
            [9] = WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_NE_RESIZE,
            [10] = WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_SE_RESIZE
        };
        wp_cursor_shape_device_v1_set_shape(
            win->run->cursor_device, win->run->enter_serial, shapes[edge]);
    }
    win->edge = edge;
}

static void toggle_maximized(struct window *win) {
    if (win->maximized)
        xdg_toplevel_unset_maximized(win->toplevel);
    else
        xdg_toplevel_set_maximized(win->toplevel);
}

static bool title_button(struct window *win, uint32_t serial, uint32_t time,
                         uint32_t button, uint32_t state) {
    enum title_part part = win->title_hover;
    if (state == WL_POINTER_BUTTON_STATE_RELEASED) {
        if (button != BTN_LEFT || !win->title_pressed)
            return false;
        if (part == win->title_pressed)
            win->run->running = false;
        win->title_pressed = TITLE_NONE;
        return true;
    }
    if (button == BTN_RIGHT && part) {
        xdg_toplevel_show_window_menu(win->toplevel, win->run->seat, serial,
                                      win->tile_x + win->ui.pointer_x,
                                      win->tile_y + win->ui.pointer_y +
                                          win->bar);
        return true;
    }
    if (button != BTN_LEFT)
        return false;
    uint32_t last = win->last_click;
    win->last_click = 0;
    if (win->edge) {
        xdg_toplevel_resize(win->toplevel, win->run->seat, serial, win->edge);
        return true;
    }
    if (part == TITLE_DRAG) {
        if (last && time - last < 400 &&
            abs(win->click_x - win->ui.pointer_x) < 5)
            toggle_maximized(win);
        else {
            win->last_click = time;
            win->click_x = win->ui.pointer_x;
            xdg_toplevel_move(win->toplevel, win->run->seat, serial);
        }
    } else
        win->title_pressed = part;
    return part != TITLE_NONE;
}

static void pointer_enter(void *data, struct wl_pointer *pointer,
                          uint32_t serial, struct wl_surface *surface,
                          wl_fixed_t x, wl_fixed_t y) {
    struct app_run *run = data;
    struct window *win = window_of(surface);

    (void)pointer;
    if (!win)
        return;
    run->pointer_on = win;
    run->enter_serial = serial;
    win->edge = UINT32_MAX;
    win->ui.pointer_inside = true;
    update_pointer(win, x, y);
    win->hover = ui_hover_at(&win->ui, win->ui.pointer_x, win->ui.pointer_y);
    request_redraw(win, CAUSE_POINTER);
}

static void pointer_leave(void *data, struct wl_pointer *pointer,
                          uint32_t serial, struct wl_surface *surface) {
    struct app_run *run = data;
    struct window *win = run->pointer_on;

    (void)pointer;
    (void)serial;
    (void)surface;
    if (!win)
        return;
    run->pointer_on = NULL;
    win->title_hover = win->title_pressed = TITLE_NONE;
    ui_leave(&win->ui);
    win->hover = UI_NO_WIDGET;
    request_redraw(win, CAUSE_POINTER);
}

enum { DRAG_MS = 60 };

static bool selecting(const struct window *win) {
    return win->ui.pressed && win->ui.pressed == win->ui.focus;
}

/* The pointer is held still past the edge of a text. */
static void keep_selecting(struct app_run *run) {
    struct window *win = run->pointer_on;

    if (!run->drag_at || io_now() < run->drag_at)
        return;
    if (!win || !selecting(win)) {
        run->drag_at = 0;
        return;
    }
    run->drag_at = io_now() + DRAG_MS;
    if (win->ui.event_count) /* the last one isn't drawn yet */
        return;
    size_t cursor = win->ui.editor.cursor;
    bool stuck = cursor == run->drag_cursor;
    run->drag_cursor = cursor;
    if (stuck || !ui_drag_text(&win->ui))
        run->drag_at = 0; /* until the pointer moves */
    if (!stuck)
        request_redraw(win, CAUSE_POINTER);
}

static void pointer_motion(void *data, struct wl_pointer *pointer,
                           uint32_t time, wl_fixed_t x, wl_fixed_t y) {
    struct app_run *run = data;
    struct window *win = run->pointer_on;

    (void)pointer;
    (void)time;
    if (!win)
        return;
    update_pointer(win, x, y);
    if (win->ui.drag_view && sw__scroll_drag(&win->ui))
        request_redraw(win, CAUSE_POINTER);
    /* Otherwise only hover changes what's drawn, so moving within a
     * button or over empty space doesn't need a frame. */
    uint64_t hover =
        ui_hover_at(&win->ui, win->ui.pointer_x, win->ui.pointer_y);
    /* Once past an edge, the timer sets the pace, not the mouse. */
    if (selecting(win) && !run->drag_at) {
        if (ui_drag_text(&win->ui)) {
            run->drag_at = io_now() + DRAG_MS;
            run->drag_cursor = SIZE_MAX;
        }
        request_redraw(win, CAUSE_POINTER);
    } else if (run->drag_at) {
        run->drag_cursor = SIZE_MAX; /* there may be more now */
    }
    if (hover != win->hover) {
        win->hover = hover;
        request_redraw(win, CAUSE_POINTER);
    }
}

static void pointer_button(void *data, struct wl_pointer *pointer,
                           uint32_t serial, uint32_t time, uint32_t button,
                           uint32_t state) {
    struct app_run *run = data;
    struct window *win = run->pointer_on;

    (void)pointer;
    if (!win)
        return;

    uint64_t id = ui_widget_at(&win->ui, win->ui.pointer_x, win->ui.pointer_y);
    win->ui.input_serial = serial;
    if (title_button(win, serial, time, button, state))
        return;
    if (button == BTN_RIGHT || button == BTN_MIDDLE) {
        if (ui_side_button(&win->ui, button == BTN_RIGHT ? UI_RIGHT : UI_MIDDLE,
                           state == WL_POINTER_BUTTON_STATE_PRESSED))
            request_redraw(win, CAUSE_BUTTON);
        return;
    }
    if (button != BTN_LEFT) {
        return;
    }
    if (state == WL_POINTER_BUTTON_STATE_PRESSED) {
        if (sw__scroll_press(&win->ui)) {
            request_redraw(win, CAUSE_BUTTON);
            return;
        }
        ui_press(&win->ui, id);
        compose_reset(&run->compose);
        run->repeat_at = 0;
        run->blink_at = io_now() + 550;
        ui_point(&win->ui, id, win->ui.pointer_x, win->ui.pointer_y, false);
    } else {
        win->ui.drag_view = 0;
        if (run->drag_at && selecting(win))
            ui_drag_text(&win->ui); /* where it was let go */
        run->drag_at = 0;
        ui_release(&win->ui, id, time);
    }
    request_redraw(win, CAUSE_BUTTON);
}

static void pointer_axis(void *data, struct wl_pointer *pointer, uint32_t time,
                         uint32_t axis, wl_fixed_t value) {
    struct app_run *run = data;
    struct window *win = run->pointer_on;

    (void)pointer;
    (void)time;
    if (!win)
        return;
    bool down = axis == WL_POINTER_AXIS_VERTICAL_SCROLL;
    float distance = (float)wl_fixed_to_double(value);
    /* A wheel says how many notches just before. A touchpad doesn't, so
     * count the 15 units that most compositors send for one. */
    float notches =
        run->notches[down] ? (float)run->notches[down] : distance / 15;
    run->notches[down] = 0;
    bool side = !down || win->ui.mods & UI_SHIFT;
    if ((side && sw__scroll_side(&win->ui, distance)) ||
        (down && sw__scroll(&win->ui, distance)) ||
        ui_wheel(&win->ui, down ? 0 : notches, down ? notches : 0))
        request_redraw(win, CAUSE_POINTER);
}

/* Seat version 5 sends these too; libwayland aborts if a listener is NULL. */
static void pointer_frame(void *data, struct wl_pointer *pointer) {
    (void)data;
    (void)pointer;
}

static void pointer_axis_source(void *data, struct wl_pointer *pointer,
                                uint32_t source) {
    (void)data;
    (void)pointer;
    (void)source;
}

static void pointer_axis_stop(void *data, struct wl_pointer *pointer,
                              uint32_t time, uint32_t axis) {
    (void)data;
    (void)pointer;
    (void)time;
    (void)axis;
}

static void pointer_axis_discrete(void *data, struct wl_pointer *pointer,
                                  uint32_t axis, int32_t discrete) {
    struct app_run *run = data;

    (void)pointer;
    run->notches[axis == WL_POINTER_AXIS_VERTICAL_SCROLL] = discrete;
}

static const struct wl_pointer_listener pointer_listener = {
    .enter = pointer_enter,
    .leave = pointer_leave,
    .motion = pointer_motion,
    .button = pointer_button,
    .axis = pointer_axis,
    .frame = pointer_frame,
    .axis_source = pointer_axis_source,
    .axis_stop = pointer_axis_stop,
    .axis_discrete = pointer_axis_discrete,
};

/* Wayland supplies the layout and modifier state. Only subscribe once
 * the app has drawn an editable field, or asks about the mouse and so about
 * Shift. */
static void keyboard_keymap(void *data, struct wl_keyboard *keyboard,
                            uint32_t format, int fd, uint32_t size) {
    struct app_run *run = data;

    (void)keyboard;
    run->repeat_at = 0;
    compose_reset(&run->compose);
    xkb_state_unref(run->keys);
    run->keys = NULL;
    if (format == WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1 && size) {
        void *map = mmap(NULL, size, PROT_READ, MAP_PRIVATE, fd, 0);
        if (map != MAP_FAILED) {
            struct xkb_context *context = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
            struct xkb_keymap *layout =
                context
                    ? xkb_keymap_new_from_buffer(context, map, size - 1,
                                                 XKB_KEYMAP_FORMAT_TEXT_V1,
                                                 XKB_KEYMAP_COMPILE_NO_FLAGS)
                    : NULL;
            if (layout)
                run->keys = xkb_state_new(layout);
            xkb_keymap_unref(layout);
            xkb_context_unref(context);
            munmap(map, size);
        }
    }
    close(fd);
    if (!run->keys)
        fail("could not load the Wayland keyboard layout");
}

static void hold_key(struct window *win, xkb_keycode_t key, bool down);

static void keyboard_enter(void *data, struct wl_keyboard *keyboard,
                           uint32_t serial, struct wl_surface *surface,
                           struct wl_array *keys) {
    struct app_run *run = data;
    struct window *win = window_of(surface);

    (void)keyboard;
    (void)serial;
    if (!win)
        return;
    run->keyboard_on = win;
    uint32_t *code;
    wl_array_for_each(code, keys)
        hold_key(win, *code + 8, true);
    run->blink_at = io_now() + 550;
    win->ui.caret_hidden = false;
    if (win->ui.has_inputs)
        request_redraw(win, CAUSE_KEY);
}

/* The window that has it doesn't any more. */
static void lose_keyboard(struct app_run *run) {
    struct window *win = run->keyboard_on;

    run->keyboard_on = NULL;
    run->repeat_at = 0;
    compose_reset(&run->compose);
    win->ui.caret_hidden = true;
    bool let_go = ui_hold(&win->ui, 0, NULL);
    if (ui_mods(&win->ui, 0) || win->ui.has_inputs || let_go)
        request_redraw(win, CAUSE_KEY);
}

static void keyboard_leave(void *data, struct wl_keyboard *keyboard,
                           uint32_t serial, struct wl_surface *surface) {
    struct app_run *run = data;

    (void)keyboard;
    (void)serial;
    (void)surface;
    if (run->keyboard_on)
        lose_keyboard(run);
}

static bool modifier(const struct app_run *run, const char *name) {
    return xkb_state_mod_name_is_active(run->keys, name,
                                        XKB_STATE_MODS_EFFECTIVE) > 0;
}

/* A key by the name that sw_shortcut has for it, in 32 bytes. */
static void name_key(xkb_keysym_t sym, char *name) {
    enum { SIZE = 32 };
    static const struct {
        xkb_keysym_t sym;
        const char *name;
    } names[] = {
        { XKB_KEY_Return, "enter" },    { XKB_KEY_KP_Enter, "enter" },
        { XKB_KEY_space, "space" },     { XKB_KEY_ISO_Left_Tab, "tab" },
        { XKB_KEY_Page_Up, "page_up" }, { XKB_KEY_Page_Down, "page_down" },
    };
    name[0] = name[1] = 0;
    if (sym > 32 && sym < 127)
        name[0] = (char)sym;
    else
        xkb_keysym_get_name(sym, name, SIZE);
    for (size_t i = 0; i < sizeof names / sizeof *names; i++)
        if (names[i].sym == sym)
            snprintf(name, SIZE, "%s", names[i].name);
}

/* For sw_shortcut. */
static void report_key(struct window *win, xkb_keysym_t sym) {
    char name[32];
    unsigned mods = (modifier(win->run, XKB_MOD_NAME_SHIFT) ? UI_SHIFT : 0) |
                    (modifier(win->run, XKB_MOD_NAME_CTRL) ? UI_CTRL : 0) |
                    (modifier(win->run, XKB_MOD_NAME_ALT) ? UI_ALT : 0);
    name_key(sym, name);
    ui_key(&win->ui, mods, name);
}

/* In a shortcut, a key means its Latin letter. If this layout has none
 * there, as with Russian, take it from another one. */
static xkb_keysym_t latin(const struct app_run *run, xkb_keycode_t key,
                          xkb_keysym_t sym) {
    struct xkb_keymap *map = xkb_state_get_keymap(run->keys);
    /* Keys without a letter, such as F1, are from 0xfe00 to 0xffff. */
    if (sym < 0x80 || (sym >= 0xfe00 && sym <= 0xffff))
        return sym;
    for (xkb_layout_index_t i = 0; i < xkb_keymap_num_layouts_for_key(map, key);
         i++) {
        const xkb_keysym_t *syms;
        if (xkb_keymap_key_get_syms_by_level(map, key, i, 0, &syms) == 1 &&
            syms[0] > 32 && syms[0] < 127)
            return syms[0];
    }
    return sym;
}

/* For sw_key_held: the key itself, whatever Shift would make of it. */
static void hold_key(struct window *win, xkb_keycode_t key, bool down) {
    char name[32];
    const xkb_keysym_t *syms;

    if (!win->ui.wants_held || !win->run->keys)
        return;
    if (down) {
        xkb_layout_index_t layout =
            xkb_state_key_get_layout(win->run->keys, key);
        if (layout == XKB_LAYOUT_INVALID)
            return;
        int count = xkb_keymap_key_get_syms_by_level(
            xkb_state_get_keymap(win->run->keys), key, layout, 0, &syms);
        if (count != 1)
            return;
        name_key(latin(win->run, key, syms[0]), name);
    }
    if (ui_hold(&win->ui, key, down ? name : NULL))
        request_redraw(win, CAUSE_KEY);
}

/* Type what a sequence of keys made. */
static void type_composed(sw_ui *ui, const char *text) {
    struct edit_event ev = { .op = EDIT_INSERT };
    /* The user's own sequences can be long, or have a line break. */
    char *clean = ui_clean_paste(text, ui_many_lines(ui));
    if (!clean)
        return;
    if (strlen(clean) < sizeof ev.text) {
        strcpy(ev.text, clean);
        free(clean);
    } else {
        ev.paste = clean;
    }
    ui_edit(ui, ev);
}

/* Returns whether to repeat it while it is held. Then serial is 0. */
static bool type_key(struct window *win, xkb_keycode_t key, uint32_t serial) {
    struct app_run *run = win->run;
    sw_ui *ui = &win->ui;
    xkb_keysym_t sym = xkb_state_key_get_one_sym(run->keys, key);
    struct edit_event ev = { .shift = modifier(run, XKB_MOD_NAME_SHIFT) };
    bool alt = modifier(run, XKB_MOD_NAME_ALT);
    if (modifier(run, XKB_MOD_NAME_LOGO))
        return false;
    ev.far = modifier(run, XKB_MOD_NAME_CTRL);
    if (ev.far)
        sym = latin(run, key, sym);
    bool tab = !ev.far && ui->has_inputs &&
               (sym == XKB_KEY_Tab || sym == XKB_KEY_ISO_Left_Tab);
    if (alt || (!ui->focus && !tab)) {
        report_key(win, latin(run, key, sym));
        return false;
    }
    if (ev.far) {
        switch (xkb_keysym_to_lower(sym)) {
        case XKB_KEY_a:
            ev.op = EDIT_ALL;
            break;
        case XKB_KEY_c:
            ev.op = EDIT_COPY;
            break;
        case XKB_KEY_x:
            ev.op = EDIT_CUT;
            break;
        case XKB_KEY_v:
            clipboard_paste(&run->clipboard, ui->focus, ui_many_lines(ui));
            return false;
        case XKB_KEY_z:
            ev.op = ev.shift ? EDIT_REDO : EDIT_UNDO;
            break;
        case XKB_KEY_y:
            ev.op = EDIT_REDO;
            break;
        default:
            ev.op = EDIT_POINT;
        }
        if (ev.op != EDIT_POINT) {
            ev.serial = serial;
            ui_edit(ui, ev);
            return ev.op == EDIT_UNDO || ev.op == EDIT_REDO;
        }
    }
    if (ui->focus && !ev.far && serial) {
        char text[256];
        switch (compose_key(&run->compose, ui->focus, sym, text, sizeof text)) {
        case COMPOSE_TYPE:
            type_composed(ui, text);
            return false;
        case COMPOSE_SWALLOW:
            return false;
        case COMPOSE_PASS:
            break;
        }
    }
    switch (sym) {
    case XKB_KEY_Tab:
    case XKB_KEY_ISO_Left_Tab:
        if (ev.far) {
            report_key(win, sym);
            return false;
        }
        if (ui_indents(ui)) {
            ev.op = EDIT_TAB;
            break;
        }
        ui_tab(ui, ev.shift);
        return false;
    case XKB_KEY_Escape:
        ui->focus = UI_NO_WIDGET;
        report_key(win, sym);
        return false;
    case XKB_KEY_Return:
    case XKB_KEY_KP_Enter:
        ev.op = EDIT_SUBMIT;
        break;
    case XKB_KEY_Left:
    case XKB_KEY_KP_Left:
        ev.op = EDIT_LEFT;
        break;
    case XKB_KEY_Right:
    case XKB_KEY_KP_Right:
        ev.op = EDIT_RIGHT;
        break;
    case XKB_KEY_Up:
    case XKB_KEY_KP_Up:
    case XKB_KEY_Page_Up:
    case XKB_KEY_KP_Page_Up:
        ev.op = EDIT_UP;
        ev.far = sym == XKB_KEY_Page_Up || sym == XKB_KEY_KP_Page_Up;
        break;
    case XKB_KEY_Down:
    case XKB_KEY_KP_Down:
    case XKB_KEY_Page_Down:
    case XKB_KEY_KP_Page_Down:
        ev.op = EDIT_DOWN;
        ev.far = sym == XKB_KEY_Page_Down || sym == XKB_KEY_KP_Page_Down;
        break;
    case XKB_KEY_Home:
    case XKB_KEY_KP_Home:
        ev.op = EDIT_HOME;
        break;
    case XKB_KEY_End:
    case XKB_KEY_KP_End:
        ev.op = EDIT_END;
        break;
    case XKB_KEY_BackSpace:
        ev.op = EDIT_BACKSPACE;
        break;
    case XKB_KEY_Delete:
    case XKB_KEY_KP_Delete:
        ev.op = EDIT_DELETE;
        break;
    default: {
        if (ev.far) {
            report_key(win, sym);
            return false;
        }
        int n = xkb_state_key_get_utf8(run->keys, key, ev.text, sizeof ev.text);
        if (n <= 0 || n >= (int)sizeof ev.text ||
            (unsigned char)ev.text[0] < 32 || ev.text[0] == 127) {
            report_key(win, sym); /* such as F5 */
            return false;
        }
        ev.op = EDIT_INSERT;
    }
    }
    ui_edit(ui, ev);
    return ev.op != EDIT_SUBMIT || (!ev.far && ui_many_lines(ui));
}

static void keyboard_key(void *data, struct wl_keyboard *keyboard,
                         uint32_t serial, uint32_t time, uint32_t code,
                         uint32_t state) {
    struct app_run *run = data;
    struct window *win = run->keyboard_on;

    (void)keyboard;
    (void)time;
    if (!win)
        return;
    xkb_keycode_t key = code + 8;
    win->ui.input_serial = serial;
    if (state == WL_KEYBOARD_KEY_STATE_RELEASED) {
        hold_key(win, key, false);
        if (key == run->repeat_key)
            run->repeat_at = 0;
        return;
    }
    if (!run->keys || !(win->ui.has_inputs || win->ui.wants_keys))
        return;
    hold_key(win, key, true);
    run->repeat_at = 0;
    bool repeat = type_key(win, key, serial);
    if (repeat && win->ui.focus && run->repeat_rate > 0 &&
        xkb_keymap_key_repeats(xkb_state_get_keymap(run->keys), key)) {
        run->repeat_key = key;
        run->repeat_at = io_now() + run->repeat_delay;
    }
    run->blink_at = io_now() + 550;
    request_redraw(win, CAUSE_KEY);
}

static void keyboard_modifiers(void *data, struct wl_keyboard *keyboard,
                               uint32_t serial, uint32_t depressed,
                               uint32_t latched, uint32_t locked,
                               uint32_t group) {
    struct app_run *run = data;
    struct window *win = &run->window;

    (void)keyboard;
    (void)serial;
    /* These can also come without the keyboard, for the pointer. */
    if (!run->keys)
        return;
    enum xkb_state_component changed = xkb_state_update_mask(
        run->keys, depressed, latched, locked, 0, 0, group);
    /* The compositor sends the current layout just after enter. */
    if ((changed & XKB_STATE_LAYOUT_EFFECTIVE) && run->keyboard_on) {
        sw_ui *ui = &run->keyboard_on->ui;
        struct held_key held[sizeof ui->held / sizeof *ui->held];
        int count = ui->held_count;
        memcpy(held, ui->held, sizeof held);
        for (int i = 0; i < count; i++)
            hold_key(run->keyboard_on, held[i].code, true);
    }
    unsigned mods = 0;
    if (modifier(run, XKB_MOD_NAME_SHIFT))
        mods |= UI_SHIFT;
    if (modifier(run, XKB_MOD_NAME_CTRL))
        mods |= UI_CTRL;
    if (modifier(run, XKB_MOD_NAME_ALT))
        mods |= UI_ALT;
    if (ui_mods(&win->ui, mods))
        request_redraw(win, CAUSE_KEY);
}

static void keyboard_repeat(void *data, struct wl_keyboard *keyboard,
                            int32_t rate, int32_t delay) {
    struct app_run *run = data;

    (void)keyboard;
    run->repeat_rate = rate > 1000 ? 1000 : rate;
    run->repeat_delay = delay;
    run->repeat_at = 0;
}

static const struct wl_keyboard_listener keyboard_listener = {
    .keymap = keyboard_keymap,
    .enter = keyboard_enter,
    .leave = keyboard_leave,
    .key = keyboard_key,
    .modifiers = keyboard_modifiers,
    .repeat_info = keyboard_repeat,
};

static void release_keyboard(struct app_run *run) {
    struct window *win = run->keyboard_on;

    if (!run->keyboard)
        return;
    if (wl_keyboard_get_version(run->keyboard) >=
        WL_KEYBOARD_RELEASE_SINCE_VERSION)
        wl_keyboard_release(run->keyboard);
    else
        wl_keyboard_destroy(run->keyboard);
    run->keyboard = NULL;
    compose_free(&run->compose);
    xkb_state_unref(run->keys);
    run->keys = NULL;
    run->keyboard_on = NULL;
    run->repeat_at = 0;
    if (win && ui_hold(&win->ui, 0, NULL))
        request_redraw(win, CAUSE_KEY);
}

static void update_keyboard(struct window *win) {
    struct app_run *run = win->run;

    if (!run->keyboard_available)
        release_keyboard(run);
    else if ((win->ui.has_inputs || win->ui.wants_mods || win->ui.wants_keys) &&
             !run->keyboard) {
        run->keyboard = wl_seat_get_keyboard(run->seat);
        wl_keyboard_add_listener(run->keyboard, &keyboard_listener, run);
    }
    if (run->keyboard && win->ui.has_inputs)
        clipboard_open(&run->clipboard);
    if (win == run->keyboard_on && !win->ui.focus)
        run->repeat_at = 0;
}

static void seat_capabilities(void *data, struct wl_seat *seat,
                              uint32_t capabilities) {
    struct app_run *run = data;

    bool has_pointer = capabilities & WL_SEAT_CAPABILITY_POINTER;
    run->keyboard_available = capabilities & WL_SEAT_CAPABILITY_KEYBOARD;
    update_keyboard(&run->window);

    if (has_pointer && !run->pointer) {
        run->pointer = wl_seat_get_pointer(seat);
        wl_pointer_add_listener(run->pointer, &pointer_listener, run);
        if (run->cursor_manager) {
            run->cursor_device = wp_cursor_shape_manager_v1_get_pointer(
                run->cursor_manager, run->pointer);
        }
    } else if (!has_pointer && run->pointer) {
        if (run->cursor_device) {
            wp_cursor_shape_device_v1_destroy(run->cursor_device);
            run->cursor_device = NULL;
        }
        wl_pointer_release(run->pointer);
        run->pointer = NULL;
        pointer_leave(run, NULL, 0, NULL);
    }
}

static void seat_name(void *data, struct wl_seat *seat, const char *name) {
    (void)data;
    (void)seat;
    (void)name;
}

static const struct wl_seat_listener seat_listener = {
    .capabilities = seat_capabilities,
    .name = seat_name,
};

/* Globals. */

static void registry_global(void *data, struct wl_registry *registry,
                            uint32_t name, const char *interface,
                            uint32_t version) {
    struct app_run *run = data;

    if (strcmp(interface, wl_compositor_interface.name) == 0) {
        /* Version 6 sends the preferred integer scale. The libwayland here can
         * be older than that, and ends the app if it gets an event that it
         * doesn't know. */
        uint32_t most = (uint32_t)wl_compositor_interface.version;
        most = most < 6 ? most : 6;
        run->shared.compositor =
            wl_registry_bind(registry, name, &wl_compositor_interface,
                             version < most ? version : most);
    } else if (strcmp(interface, "wl_subcompositor") == 0) {
        run->shared.subcompositor_name = name;
    } else if (strcmp(interface, wp_viewporter_interface.name) == 0) {
        run->shared.viewporter =
            wl_registry_bind(registry, name, &wp_viewporter_interface, 1);
    } else if (strcmp(interface,
                      wp_fractional_scale_manager_v1_interface.name) == 0) {
        run->scale_manager = wl_registry_bind(
            registry, name, &wp_fractional_scale_manager_v1_interface, 1);
    } else if (!strcmp(interface, wl_data_device_manager_interface.name) &&
               !run->clipboard.manager) {
        run->clipboard.manager = wl_registry_bind(
            registry, name, &wl_data_device_manager_interface, 1);
    } else if (strcmp(interface, wl_shm_interface.name) == 0) {
        run->shm = wl_registry_bind(registry, name, &wl_shm_interface, 1);
    } else if (strcmp(interface, wl_seat_interface.name) == 0 && !run->seat) {
        run->seat = wl_registry_bind(registry, name, &wl_seat_interface,
                                     version < 5 ? version : 5);
        run->clipboard.seat = run->seat;
        wl_seat_add_listener(run->seat, &seat_listener, run);
    } else if (strcmp(interface, zxdg_decoration_manager_v1_interface.name) ==
               0) {
        run->manager = wl_registry_bind(
            registry, name, &zxdg_decoration_manager_v1_interface, 1);
    } else if (strcmp(interface, xdg_wm_base_interface.name) == 0) {
        run->wm_base = wl_registry_bind(registry, name, &xdg_wm_base_interface,
                                        version < 2 ? version : 2);
        xdg_wm_base_add_listener(run->wm_base, &wm_base_listener, NULL);
    } else if (strcmp(interface, wp_cursor_shape_manager_v1_interface.name) ==
               0) {
        run->cursor_manager = wl_registry_bind(
            registry, name, &wp_cursor_shape_manager_v1_interface, 1);
    }
}

static void registry_global_remove(void *data, struct wl_registry *registry,
                                   uint32_t name) {
    (void)data;
    (void)registry;
    (void)name;
}

static const struct wl_registry_listener registry_listener = {
    .global = registry_global,
    .global_remove = registry_global_remove,
};

/* Run. */

void close_window(struct window *win) {
    struct app_run *run = win->run;

    if (win->ui.update_surfaces) {
        win->ui.update_surfaces(&win->ui, true);
    }
    win->ui.host.parent = NULL;
    if (run->pointer_on == win) {
        run->pointer_on = NULL;
        ui_leave(&win->ui);
    }
    if (run->keyboard_on == win) {
        lose_keyboard(run);
    }
    if (win->frame) {
        wl_callback_destroy(win->frame);
    }
    for (int i = 0; i < BUFFERS; i++) {
        buffer_destroy(&win->buffers[i]);
    }
    if (win->decoration)
        zxdg_toplevel_decoration_v1_destroy(win->decoration);
    if (win->layer) {
        run->docking->close(win);
    }
    if (win->toplevel) {
        xdg_toplevel_destroy(win->toplevel);
    }
    if (win->xdg_surface) {
        xdg_surface_destroy(win->xdg_surface);
    }
    if (win->fractional_scale) {
        wp_fractional_scale_v1_destroy(win->fractional_scale);
    }
    if (win->viewport) {
        wp_viewport_destroy(win->viewport);
    }
    if (win->in_tile) {
        wl_subsurface_destroy(win->in_tile);
    }
    if (win->surface) {
        wl_surface_destroy(win->surface);
    }
    if (win->tile) {
        wp_viewport_destroy(win->tile_viewport);
        wl_surface_destroy(win->tile);
        buffer_destroy(&win->tile_pixel);
    }
    win->ui.shaped = false; /* the next surface has yet to be told */
    size_t kept = offsetof(struct window, surface);
    memset((char *)win + kept, 0, sizeof *win - kept);
}

static void cleanup(struct app_run *run) {
    release_keyboard(run);
    if (run->loop.work_join && run->window.surface) {
        /* This can wait for the app's other threads: not in sight. */
        wl_surface_attach(run->window.surface, NULL, 0, 0);
        wl_surface_commit(run->window.surface);
        wl_display_flush(run->shared.display);
    }
    io_loop_close(&run->loop);
    clipboard_close(&run->clipboard);
    if (run->shared.close_desktop) {
        run->shared.close_desktop(&run->shared);
    }
    close_window(&run->window);
    ui_free(&run->window.ui);
    system_theme_close(&run->shared.system);
    if (run->docking) {
        run->docking->end(run);
    }
    if (run->manager)
        zxdg_decoration_manager_v1_destroy(run->manager);
    if (run->scale_manager) {
        wp_fractional_scale_manager_v1_destroy(run->scale_manager);
    }
    if (run->shared.viewporter) {
        wp_viewporter_destroy(run->shared.viewporter);
    }
    if (run->cursor_device) {
        wp_cursor_shape_device_v1_destroy(run->cursor_device);
    }
    if (run->pointer) {
        wl_pointer_release(run->pointer);
    }
    if (run->cursor_manager) {
        wp_cursor_shape_manager_v1_destroy(run->cursor_manager);
    }
    if (run->seat) {
        wl_seat_release(run->seat);
    }
    if (run->wm_base) {
        xdg_wm_base_destroy(run->wm_base);
    }
    if (run->shm) {
        wl_shm_destroy(run->shm);
    }
    if (run->shared.compositor) {
        wl_compositor_destroy(run->shared.compositor);
    }
    if (run->shared.registry) {
        wl_registry_destroy(run->shared.registry);
    }
    if (run->shared.display) {
        wl_display_disconnect(run->shared.display);
    }
}

static bool check_app(const sw_app *app) {
    if (!app) {
        fail("sw_run: app is NULL; pass a sw_app");
        return false;
    }
    if (app->width < 0 || app->height < 0) {
        fail(
            "sw_run: app.width and app.height can't be negative (got %d x %d); "
            "leave them 0 to fit the content",
            app->width, app->height);
        return false;
    }
    if ((app->max_width && app->max_width < app->width) ||
        (app->max_height && app->max_height < app->height)) {
        fail("sw_run: app.max_width and app.max_height can't be less than "
             "app.width and app.height; leave them 0 for no limit");
        return false;
    }
    if (app->steps_per_second < 0 || (!app->step && app->steps_per_second)) {
        fail("sw_run: app.steps_per_second is %d; set app.step too, and how "
             "often to call it, or 0 for 60 times a second",
             app->steps_per_second);
        return false;
    }
    if (app->max_fps < 0) {
        fail(
            "sw_run: app.max_fps can't be negative (got %d); leave it 0 for %d "
            "frames a second",
            app->max_fps, DEFAULT_FPS);
        return false;
    }
    return true;
}

static bool wayland_connect(struct app_run *run) {
    run->shared.display = wl_display_connect(NULL);
    if (!run->shared.display) {
        fail("can't connect to a Wayland display; is WAYLAND_DISPLAY set?");
        return false;
    }
    run->shared.registry = wl_display_get_registry(run->shared.display);
    wl_registry_add_listener(run->shared.registry, &registry_listener, run);
    /* One roundtrip for the globals, one for the seat's capabilities. */
    wl_display_roundtrip(run->shared.display);
    wl_display_roundtrip(run->shared.display);

    const char *missing = !run->shared.compositor ? "wl_compositor"
                          : !run->shm             ? "wl_shm"
                          : !run->wm_base         ? "xdg_wm_base"
                                                  : NULL;
    if (missing) {
        fail("the compositor doesn't offer %s", missing);
        return false;
    }
    return true;
}

/* Scale. */

static void set_scale(struct window *win, unsigned scale120) {
    if (scale120 == 0 || scale120 == win->ui.scale120) {
        return;
    }
    ui_set_scale(&win->ui, scale120);
    win->rescaled = true;
    if (win->run->debug) {
        fprintf(stderr, "swan: scale %.3fx\n", scale120 / 120.0);
    }
    request_redraw(win, CAUSE_CONFIGURE);
}

static void fractional_preferred_scale(void *data,
                                       struct wp_fractional_scale_v1 *scale,
                                       uint32_t scale120) {
    (void)scale;
    set_scale(data, scale120);
}

static const struct wp_fractional_scale_v1_listener
    fractional_scale_listener = {
        .preferred_scale = fractional_preferred_scale,
    };

static void surface_enter(void *data, struct wl_surface *surface,
                          struct wl_output *output) {
    (void)data;
    (void)surface;
    (void)output;
}

static void surface_leave(void *data, struct wl_surface *surface,
                          struct wl_output *output) {
    (void)data;
    (void)surface;
    (void)output;
}

/* Whole-number scale, used only when fractional scaling isn't available. */
static void surface_preferred_buffer_scale(void *data,
                                           struct wl_surface *surface,
                                           int32_t factor) {
    struct window *win = data;

    (void)surface;
    if (!win->fractional_scale && factor > 0 && factor <= 16) {
        set_scale(win, (unsigned)factor * 120);
    }
}

static void surface_preferred_buffer_transform(void *data,
                                               struct wl_surface *surface,
                                               uint32_t transform) {
    (void)data;
    (void)surface;
    (void)transform;
}

static const struct wl_surface_listener surface_listener = {
    .enter = surface_enter,
    .leave = surface_leave,
    .preferred_buffer_scale = surface_preferred_buffer_scale,
    .preferred_buffer_transform = surface_preferred_buffer_transform,
};

/* Make the surface that the compositor sees, and put the app's on it. Without
 * the protocols for this, the app's is the window, and may be in a corner. */
SMALL static void open_tile(struct window *win) {
    const struct ui_shared *shared = &win->run->shared;

    if (!shared->viewporter || !shared->subcompositor_name)
        return;
    struct wl_subcompositor *manager =
        wl_registry_bind(shared->registry, shared->subcompositor_name,
                         &wl_subcompositor_interface, 1);
    struct wl_region *nowhere = wl_compositor_create_region(shared->compositor);
    win->tile = wl_compositor_create_surface(shared->compositor);
    wl_surface_add_listener(win->tile, &surface_listener, win);
    wl_surface_set_input_region(win->tile, nowhere);
    win->tile_viewport =
        wp_viewporter_get_viewport(shared->viewporter, win->tile);
    win->in_tile =
        wl_subcompositor_get_subsurface(manager, win->surface, win->tile);
    wl_region_destroy(nowhere);
    wl_subcompositor_destroy(manager);
}

void open_window(struct window *win) {
    const struct docking *docking = win->run->docking;

    if (docking && docking->waits(win->run)) {
        return;
    }
    win->surface = wl_compositor_create_surface(win->run->shared.compositor);
    win->ui.host.parent = win->surface;
    wl_surface_add_listener(win->surface, &surface_listener, win);
    /* Fractional scaling needs both protocols: one reports the scale, the
     * other lets a larger buffer cover the same logical size. */
    if (win->run->shared.viewporter && win->run->scale_manager) {
        win->viewport = wp_viewporter_get_viewport(win->run->shared.viewporter,
                                                   win->surface);
        win->fractional_scale =
            wp_fractional_scale_manager_v1_get_fractional_scale(
                win->run->scale_manager, win->surface);
        wp_fractional_scale_v1_add_listener(win->fractional_scale,
                                            &fractional_scale_listener, win);
    }
    if (docking && docking->open(win)) {
        wl_surface_commit(win->surface);
        return;
    }
    if (win->ui.max_width || win->ui.max_height)
        open_tile(win);
    struct wl_surface *top = win->tile ? win->tile : win->surface;
    win->xdg_surface = xdg_wm_base_get_xdg_surface(win->run->wm_base, top);
    xdg_surface_add_listener(win->xdg_surface, &xdg_surface_listener, win);
    win->toplevel = xdg_surface_get_toplevel(win->xdg_surface);
    xdg_toplevel_add_listener(win->toplevel, &toplevel_listener, win);
    win->client_side = !win->run->manager;
    if (win->run->manager) {
        win->decoration = zxdg_decoration_manager_v1_get_toplevel_decoration(
            win->run->manager, win->toplevel);
        zxdg_toplevel_decoration_v1_add_listener(win->decoration,
                                                 &decoration_listener, win);
        zxdg_toplevel_decoration_v1_set_mode(
            win->decoration, ZXDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE);
    }
    xdg_toplevel_set_title(win->toplevel, win->ui.name);
    xdg_toplevel_set_app_id(win->toplevel, win->ui.name);
    wl_surface_commit(top);
}

/* Show the child surfaces again, without the app or the window's pixels. They
 * wait for the window's commit, and its frame callback gives the pace. */
static void move_surfaces(struct window *win) {
    win->ui.surface_lost = false;
    win->ui.update_surfaces(&win->ui, false);
    if (win->ui.surface_lost) {
        request_redraw(win, CAUSE_MOTION);
        return;
    }
    if (win->run->debug) {
        fprintf(stderr, "swan: surfaces moved\n");
    }
    win->frame = wl_surface_frame(win->surface);
    wl_callback_add_listener(win->frame, &frame_listener, win);
    commit(win);
}

static void show_frame(struct window *win) {
    sw_ui *ui = &win->ui;
    double now = now_seconds();

    ui->frame_ms = win->last_frame = io_now();
    if (!ui->shared->clock_started) {
        ui->shared->clock_started = true;
        ui->shared->clock_start = now;
    }
    ui->time = (float)(now - ui->shared->clock_start);
    run_steps(win->run);
    if (win->needs_redraw) {
        redraw(win);
    } else if (win->motion == UI_SURFACES_MOVE) {
        move_surfaces(win);
    }
}

static bool pasted(sw_io *io, void *data, ptrdiff_t n) {
    struct app_run *run = data;

    (void)io;
    return clipboard_read(&run->clipboard, &run->window.ui, n);
}

static bool open_loop(struct app_run *run) {
    int error = io_loop_open(&run->loop);

    if (error == -EPERM || error == -EACCES) {
        fail("io_uring is blocked on this system, and swan needs it; check "
             "the kernel.io_uring_disabled sysctl, or the container's "
             "seccomp profile");
    } else if (error == -ENOSYS) {
        fail("swan needs io_uring from Linux 5.11 or later");
    } else if (error < 0) {
        fail("can't set up io_uring: %s", strerror(-error));
    }
    return error == 0;
}

static bool theme_touched(sw_io *io, void *data, ptrdiff_t n);

static void watch_theme(struct app_run *run) {
    if (run->shared.system.fd >= 0) {
        run->theme_read =
            sw_io_read(&run->io, run->shared.system.fd, run->theme_events,
                       sizeof run->theme_events, theme_touched);
    }
}

/* Coalesce writes to the theme, ignoring unrelated files. */
static bool theme_touched(sw_io *io, void *data, ptrdiff_t n) {
    struct app_run *run = data;
    int64_t now = io_now();

    (void)io;
    run->theme_read = 0;
    if (n <= 0) {
        return false;
    }
    if (!system_theme_changed(&run->shared.system, run->theme_events,
                              (size_t)n)) {
        watch_theme(run);
        return false;
    }
    if (!run->theme_at) {
        run->theme_by = now + THEME_LATEST;
    }
    run->theme_at = now + THEME_SETTLES;
    if (run->theme_at > run->theme_by)
        run->theme_at = run->theme_by;
    watch_theme(run);
    return false; /* follow_theme draws, if it did change */
}

/* Read the theme again a moment after it changed, or stop watching it once the
 * app has chosen one. The read ends before its descriptor is closed. */
static void follow_theme(struct app_run *run) {
    struct system_theme *system = &run->shared.system;

    if (run->window.ui.theme != &system->theme) {
        if (system->fd >= 0) {
            sw_io_cancel(&run->io, run->theme_read);
            system_theme_close(system);
            run->theme_at = 0;
        }
    } else if (run->theme_at && io_now() >= run->theme_at) {
        run->theme_at = 0;
        sw_io_cancel(&run->io, run->theme_read);
        if (system_theme_reload(system)) {
            request_redraw(&run->window, CAUSE_THEME);
        }
        watch_theme(run);
    }
}

/* The wait in ms until then, if that is less than wake, or wake is -1. */
static int64_t sooner(int64_t wake, int64_t then) {
    int64_t left = then - io_now();

    if (left < 0) {
        left = 0;
    }
    return wake < 0 || left < wake ? left : wake;
}

/* Wait for Wayland events, the app's events or a deadline, then dispatch. */
static bool wait_and_dispatch(struct app_run *run) {
    while (wl_display_prepare_read(run->shared.display) != 0) {
        if (wl_display_dispatch_pending(run->shared.display) < 0) {
            return false;
        }
    }
    wl_display_flush(run->shared.display);

    /* Wake for a frame held back by the cap, or the text field. io_wait
     * adds the app's timers. */
    int64_t wake = frame_wait(&run->window);
    /* Once requested, let the frame cap or compositor set the next wake. */
    int64_t debounce = run->window.ui.debounce_at;
    if (debounce && !run->window.needs_redraw)
        wake = sooner(wake, debounce);
    struct window *typing = run->keyboard_on;
    if (typing && typing->ui.focus) {
        wake = sooner(wake, run->repeat_at ? run->repeat_at : run->blink_at);
    }
    if (run->drag_at)
        wake = sooner(wake, run->drag_at);
    if (run->theme_at)
        wake = sooner(wake, run->theme_at);

    bool display;
    int error = io_wait(&run->loop, wl_display_get_fd(run->shared.display),
                        wake, &display);
    if (display) {
        if (wl_display_read_events(run->shared.display) < 0) {
            return false;
        }
    } else {
        wl_display_cancel_read(run->shared.display);
    }
    if (error < 0) {
        fail("waiting on io_uring failed: %s", strerror(-error));
        return false;
    }
    if (wl_display_dispatch_pending(run->shared.display) < 0) {
        return false;
    }

    follow_theme(run);
    keep_selecting(run);
    typing = run->keyboard_on;
    if (typing && typing->ui.focus) {
        int64_t now = io_now();
        if (run->repeat_at && now >= run->repeat_at) {
            type_key(typing, run->repeat_key, 0);
            run->repeat_at = now + 1000 / run->repeat_rate;
            run->blink_at = now + 550;
            request_redraw(typing, CAUSE_KEY);
        } else if (!run->repeat_at && now >= run->blink_at) {
            typing->ui.caret_hidden = !typing->ui.caret_hidden;
            run->blink_at = now + 550;
            request_redraw(typing, CAUSE_KEY);
        }
    }
    if (debounce && !run->window.needs_redraw && io_now() >= debounce)
        request_redraw(&run->window, CAUSE_KEY);
    if (io_dispatch(&run->loop)) {
        request_redraw(&run->window, CAUSE_EVENT);
    }
    return true;
}

static void desktop_changed(void *data) {
    struct app_run *run = data;

    request_redraw(&run->window, CAUSE_EVENT);
}

static int run_app(const sw_app *app, const struct shot_tools *tools) {
    if (!check_app(app)) {
        return 1;
    }

    struct app_run *run = calloc(1, sizeof *run);
    if (!run) {
        fail("out of memory");
        return 1;
    }
    struct window *win = &run->window;
    win->run = run;
    run->app = app;
    run->io = (sw_io){ .loop = &run->loop, .state = run };
    run->app_io = (sw_io){ .loop = &run->loop, .state = app->state };
    run->clipboard.fd = -1;
    run->clipboard.io = &run->io;
    run->clipboard.pasted = pasted;
    int status = 0;
    run->shared.system.fd = -1;
    if (!ui_open(&win->ui, app, &run->shared)) {
        status = 1;
        goto done;
    }
    win->ui.app_io = &run->app_io;
    const char *shot = getenv("SWAN_SHOT");
    if (shot && *shot) {
        if (app->start) {
            app->start(&run->app_io, app->state);
        }
        status = sw__shot(&win->ui, &run->loop, shot, tools) ? 0 : 1;
        io_stop_clock(0);
        goto done;
    }
    win->ui.clipboard = &run->clipboard;
    win->ui.copy_selection = clipboard_copy;
    win->want_width = app->width;
    win->want_height = app->height;
    const char *size_file = getenv("SWAN_SIZE_FILE");
    run->size_file = size_file && *size_file ? size_file : NULL;
    load_size(win);
    win->ui.width = win->want_width;
    win->ui.height = win->want_height;
    run->running = true;
    const char *debug = getenv("SWAN_DEBUG");
    run->debug = debug && *debug && strcmp(debug, "0") != 0;

    if (!open_loop(run) || !wayland_connect(run)) {
        status = 1;
        goto done;
    }
    run->shared.app = run;
    run->shared.changed = desktop_changed;

    /* Run new timers once before the first frame, so draw starts from
     * real state. */
    if (app->start) {
        app->start(&run->app_io, app->state);
    }
    io_dispatch(&run->loop);
    watch_theme(run);

    sw__fit(&win->ui);
    win->want_width = win->ui.width;
    win->want_height = win->ui.height;
    run->started = true;
    open_window(win);

    while (run->running) {
        if (frame_wait(win) == 0) {
            show_frame(win);
        }
        if (!wait_and_dispatch(run)) {
            fail("lost the connection to the compositor");
            status = 1;
            break;
        }
    }

done:
    cleanup(run);
    free(run);
    return status;
}

int sw_run(const sw_app *app) {
    return run_app(app, NULL);
}

int sw_run_shot(const sw_app *app) {
    return run_app(app, &sw__shot_tools);
}
