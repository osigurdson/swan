/* swan: one regular xdg-shell window drawn into wl_shm, immediate-mode
 * widgets and rows, and the app's poll schedule. Drawing lives in canvas.c and
 * glyphs in tiny-font.c.
 *
 * Only the functions declared in swan.h are exported; the Makefile hides the
 * rest of the library's symbols. */
#define _GNU_SOURCE
#include "swan.h"
#include "canvas.h"
#include "font-default.h"
#include "cursor-shape-v1-client-protocol.h"
#include "fractional-scale-v1-client-protocol.h"
#include "viewporter-client-protocol.h"
#include "xdg-shell-client-protocol.h"
#include <errno.h>
#include <linux/input-event-codes.h>
#include <poll.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
#include <wayland-client.h>

/* Default look and layout, in logical pixels. One place to tune them. */
enum {
	PADDING = 8,
	GAP = 8,
	BOX_SIZE = 32,
	CONTROL_HEIGHT =
		UI_ROW_HEIGHT, /* buttons and labels line up in a row */
	BUTTON_MIN_WIDTH = 64,
	BUTTON_TEXT_PADDING = 12,
	BUTTON_RADIUS = 6,
	TEXT_SIZE = 14,
	MAX_WIDGETS = 256,
	BUFFERS = 2,
	NO_WIDGET = -1,
};

static const uint32_t COLOR_BACKGROUND = 0xff1e1e22;
static const uint32_t COLOR_BUTTON = 0xff3a3a44;
static const uint32_t COLOR_BUTTON_HOVER = 0xff4a4a58;
static const uint32_t COLOR_BUTTON_PRESSED = 0xff60607a;
static const uint32_t COLOR_BUTTON_BORDER = 0xff6a6a7a;
static const uint32_t COLOR_TEXT = 0xffe0e2e8;

struct buffer {
	struct wl_buffer *wl;
	uint32_t *pixels;
	size_t size;
	int width, height;
	bool busy;
};

struct ui {
	const struct swan_config *config;

	/* Wayland objects. */
	struct wl_display *display;
	struct wl_registry *registry;
	struct wl_compositor *compositor;
	struct wl_shm *shm;
	struct wl_seat *seat;
	struct wl_pointer *pointer;
	struct xdg_wm_base *wm_base;
	struct wp_cursor_shape_manager_v1 *cursor_manager;
	struct wp_cursor_shape_device_v1 *cursor_device;
	struct wp_viewporter *viewporter;
	struct wp_fractional_scale_manager_v1 *scale_manager;
	struct wl_surface *surface;
	struct wp_viewport *viewport;
	struct wp_fractional_scale_v1 *fractional_scale;
	struct xdg_surface *xdg_surface;
	struct xdg_toplevel *toplevel;
	struct buffer buffers[BUFFERS];

	/* Window state. width and height are logical pixels; the buffer is
	 * width x height scaled by scale120 / 120. */
	int width, height;
	unsigned scale120;
	bool configured;
	bool running;
	bool needs_redraw;
	int64_t next_poll; /* monotonic ms of the next poll call, or -1 for none */

	/* Pointer state. Widgets are identified by call order within a frame. */
	bool pointer_inside;
	int pointer_x, pointer_y;
	int pressed; /* widget the left button went down on, or NO_WIDGET */
	int released; /* widget clicked since the last frame, or NO_WIDGET */

	/* The frame being drawn. */
	bool in_frame;
	bool acted; /* a widget reported an action this frame */

	/* SWAN_DEBUG=1 logs each frame and what caused it. */
	bool debug;
	unsigned causes;
	struct canvas canvas;
	struct tiny_font *font;
	struct rect last_rects[MAX_WIDGETS];
	int last_count;
	struct rect rects[MAX_WIDGETS];
	int count;
	bool in_row;
	int cursor_x, cursor_y, row_height;
};

/* Misuse is reported loudly: name the call and the fix, then abort. */
static void misuse(const char *call, const char *fmt, ...)
{
	va_list args;

	fprintf(stderr, "swan: %s: ", call);
	va_start(args, fmt);
	vfprintf(stderr, fmt, args);
	va_end(args);
	fputc('\n', stderr);
	abort();
}

static void check_frame(struct ui *ui, const char *call)
{
	if (!ui) {
		misuse(call,
		       "ui is NULL; pass the ui given to your frame function");
	}
	if (!ui->in_frame) {
		misuse(call,
		       "called outside frame; widget calls only work inside the frame function");
	}
}

static void fail(const char *fmt, ...)
{
	va_list args;

	fprintf(stderr, "swan: ");
	va_start(args, fmt);
	vfprintf(stderr, fmt, args);
	va_end(args);
	fputc('\n', stderr);
}

static int64_t now_ms(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

enum {
	CAUSE_CONFIGURE = 1,
	CAUSE_POINTER = 2,
	CAUSE_BUTTON = 4,
	CAUSE_POLL = 8,
	CAUSE_ACTION = 16,
};

static void request_redraw(struct ui *ui, unsigned cause)
{
	ui->needs_redraw = true;
	ui->causes |= cause;
}

static void log_frame(struct ui *ui, const struct buffer *buffer)
{
	static const char *const names[] = { "configure", "pointer", "button",
					     "poll", "action" };
	struct timespec wall;

	timespec_get(&wall, TIME_UTC);
	fprintf(stderr, "swan: frame at %lld.%03ld buffer %d because",
		(long long)wall.tv_sec % 100, wall.tv_nsec / 1000000,
		(int)(buffer - ui->buffers));
	for (int i = 0; i < 5; i++) {
		if (ui->causes & (1u << i)) {
			fprintf(stderr, " %s", names[i]);
		}
	}
	fputc('\n', stderr);
}

/* Layout. */

static bool contains(struct rect r, int x, int y)
{
	return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h;
}

static int widget_at(const struct ui *ui, int x, int y)
{
	for (int i = 0; i < ui->last_count; i++) {
		if (contains(ui->last_rects[i], x, y)) {
			return i;
		}
	}
	return NO_WIDGET;
}

static int place(struct ui *ui, const char *call, int w, int h)
{
	if (ui->count == MAX_WIDGETS) {
		misuse(call, "more than %d widgets in one frame", MAX_WIDGETS);
	}

	int id = ui->count++;
	ui->rects[id] = (struct rect){ ui->cursor_x, ui->cursor_y, w, h };
	if (ui->in_row) {
		ui->cursor_x += w + GAP;
		if (h > ui->row_height) {
			ui->row_height = h;
		}
	} else {
		ui->cursor_y += h + GAP;
	}
	return id;
}

void ui_row_begin(struct ui *ui)
{
	check_frame(ui, "ui_row_begin");
	if (ui->canvas.clipped) {
		misuse("ui_clip_begin",
		       "clip still active at the end of frame; call ui_clip_end");
	}
	if (ui->in_row) {
		misuse("ui_row_begin",
		       "rows don't nest; call ui_row_end first");
	}
	ui->in_row = true;
	ui->row_height = 0;
}

void ui_row_end(struct ui *ui)
{
	check_frame(ui, "ui_row_end");
	if (!ui->in_row) {
		misuse("ui_row_end", "no row is open; call ui_row_begin first");
	}
	ui->in_row = false;
	ui->cursor_x = PADDING;
	ui->cursor_y += ui->row_height + GAP;
}

/* Widgets. */

void ui_box(struct ui *ui, uint32_t argb)
{
	check_frame(ui, "ui_box");
	int id = place(ui, "ui_box", BOX_SIZE, BOX_SIZE);
	canvas_fill(&ui->canvas, scale_rect(ui->rects[id], ui->scale120), argb);
}

/* Text is measured in buffer pixels; layout needs logical pixels, rounded up
 * so the text always fits. */
static int text_width_logical(const struct ui *ui, const char *text)
{
	int width = canvas_text_width(ui->font, text);

	return (int)(((int64_t)width * 120 + ui->scale120 - 1) / ui->scale120);
}

/* The baseline that centres a line of text vertically in r (buffer pixels). */
static int text_baseline(const struct ui *ui, struct rect r)
{
	struct tiny_font_metrics m = tiny_font_metrics(ui->font);
	int text_height = m.ascender - m.descender;

	return r.y + (r.h - text_height) / 2 + m.ascender;
}

void ui_label(struct ui *ui, const char *text)
{
	check_frame(ui, "ui_label");
	if (!text) {
		misuse("ui_label", "text is NULL; pass a string, such as \"\"");
	}

	int id = place(ui, "ui_label", text_width_logical(ui, text),
		       CONTROL_HEIGHT);
	struct rect r = scale_rect(ui->rects[id], ui->scale120);
	canvas_text(&ui->canvas, ui->font, r.x, text_baseline(ui, r), text,
		    COLOR_TEXT);
}

bool ui_button(struct ui *ui, const char *text)
{
	check_frame(ui, "ui_button");
	if (!text) {
		misuse("ui_button",
		       "text is NULL; pass a label such as \"OK\"");
	}

	int width = text_width_logical(ui, text) + 2 * BUTTON_TEXT_PADDING;
	if (width < BUTTON_MIN_WIDTH) {
		width = BUTTON_MIN_WIDTH;
	}
	int id = place(ui, "ui_button", width, CONTROL_HEIGHT);
	struct rect r = ui->rects[id];
	bool hover = ui->pointer_inside &&
		     contains(r, ui->pointer_x, ui->pointer_y);
	uint32_t color = COLOR_BUTTON;

	if (ui->pressed == id && hover) {
		color = COLOR_BUTTON_PRESSED;
	} else if (hover && ui->pressed == NO_WIDGET) {
		color = COLOR_BUTTON_HOVER;
	}
	struct rect pr = scale_rect(r, ui->scale120);
	int text_width = canvas_text_width(ui->font, text);
	/* A rounded border: the border colour, then the face inset by its
	 * width. */
	float radius = BUTTON_RADIUS * ui->scale120 / 120.0f;
	int border = scale_length(1, ui->scale120);
	struct rect face = { pr.x + border, pr.y + border, pr.w - 2 * border,
			     pr.h - 2 * border };
	canvas_fill_rounded(&ui->canvas, pr, radius, COLOR_BUTTON_BORDER);
	canvas_fill_rounded(&ui->canvas, face, radius - border, color);
	canvas_text(&ui->canvas, ui->font, pr.x + (pr.w - text_width) / 2,
		    text_baseline(ui, pr), text, COLOR_TEXT);

	if (ui->released == id) {
		ui->released = NO_WIDGET;
		ui->acted = true;
		return true;
	}
	return false;
}

/* Building blocks for components. */

static struct rect from_ui_rect(struct ui_rect r)
{
	return (struct rect){ r.x, r.y, r.w, r.h };
}

struct ui_rect ui_space(struct ui *ui, int w, int h)
{
	check_frame(ui, "ui_space");
	if (w < 0 || h < 0) {
		misuse("ui_space", "size %d x %d is negative; pass 0 or more",
		       w, h);
	}

	int id = place(ui, "ui_space", w, h);
	struct rect r = ui->rects[id];
	return (struct ui_rect){ r.x, r.y, r.w, r.h };
}

void ui_fill(struct ui *ui, struct ui_rect r, int radius, uint32_t argb)
{
	check_frame(ui, "ui_fill");
	if (radius < 0) {
		misuse("ui_fill", "radius is %d; pass 0 for square corners",
		       radius);
	}
	canvas_fill_rounded(&ui->canvas,
			    scale_rect(from_ui_rect(r), ui->scale120),
			    radius * ui->scale120 / 120.0f, argb);
}

void ui_clip_begin(struct ui *ui, struct ui_rect r, int radius)
{
	check_frame(ui, "ui_clip_begin");
	if (ui->canvas.clipped) {
		misuse("ui_clip_begin",
		       "clips don't nest; call ui_clip_end first");
	}
	if (radius < 0) {
		misuse("ui_clip_begin",
		       "radius is %d; pass 0 for square corners", radius);
	}
	ui->canvas.clipped = true;
	ui->canvas.clip = scale_rect(from_ui_rect(r), ui->scale120);
	ui->canvas.clip_radius = radius * ui->scale120 / 120.0f;
}

void ui_clip_end(struct ui *ui)
{
	check_frame(ui, "ui_clip_end");
	if (!ui->canvas.clipped) {
		misuse("ui_clip_end",
		       "no clip is active; call ui_clip_begin first");
	}
	ui->canvas.clipped = false;
}

void ui_text(struct ui *ui, int x, int y, const char *text, uint32_t argb)
{
	check_frame(ui, "ui_text");
	if (!text) {
		misuse("ui_text", "text is NULL; pass a string, such as \"\"");
	}

	struct tiny_font_metrics m = tiny_font_metrics(ui->font);
	canvas_text(&ui->canvas, ui->font, scale_length(x, ui->scale120),
		    scale_length(y, ui->scale120) + m.ascender, text, argb);
}

int ui_text_width(struct ui *ui, const char *text)
{
	check_frame(ui, "ui_text_width");
	if (!text) {
		misuse("ui_text_width",
		       "text is NULL; pass a string, such as \"\"");
	}
	return text_width_logical(ui, text);
}

int ui_text_height(struct ui *ui)
{
	check_frame(ui, "ui_text_height");
	struct tiny_font_metrics m = tiny_font_metrics(ui->font);
	int height = m.ascender - m.descender;
	return (int)(((int64_t)height * 120 + ui->scale120 - 1) / ui->scale120);
}

/* Buffers. */

static void buffer_release(void *data, struct wl_buffer *wl_buffer)
{
	(void)wl_buffer;
	((struct buffer *)data)->busy = false;
}

static const struct wl_buffer_listener buffer_listener = {
	.release = buffer_release
};

static void buffer_destroy(struct buffer *buffer)
{
	if (buffer->wl) {
		wl_buffer_destroy(buffer->wl);
	}
	if (buffer->pixels) {
		munmap(buffer->pixels, buffer->size);
	}
	*buffer = (struct buffer){ 0 };
}

static bool buffer_create(struct ui *ui, struct buffer *buffer, int width,
			  int height)
{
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
	void *pixels =
		mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
	if (pixels == MAP_FAILED) {
		fail("mmap failed: %s", strerror(errno));
		close(fd);
		return false;
	}

	struct wl_shm_pool *pool =
		wl_shm_create_pool(ui->shm, fd, (int32_t)size);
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

/* A free buffer of the current size, or NULL if both are with the compositor. */
static struct buffer *next_buffer(struct ui *ui)
{
	int width = scale_length(ui->width, ui->scale120);
	int height = scale_length(ui->height, ui->scale120);

	if (width < 1) {
		width = 1;
	}
	if (height < 1) {
		height = 1;
	}
	for (int i = 0; i < BUFFERS; i++) {
		struct buffer *buffer = &ui->buffers[i];
		if (buffer->busy) {
			continue;
		}
		if (buffer->wl &&
		    (buffer->width != width || buffer->height != height)) {
			buffer_destroy(buffer);
		}
		if (!buffer->wl && !buffer_create(ui, buffer, width, height)) {
			return NULL;
		}
		return buffer;
	}
	return NULL;
}

/* Frame. */

static void redraw(struct ui *ui)
{
	struct buffer *buffer = next_buffer(ui);

	if (!buffer) {
		if (ui->debug) {
			fprintf(stderr,
				"swan: no free buffer, waiting for a release\n");
		}
		return; /* try again when a buffer is released */
	}
	ui->needs_redraw = false;
	unsigned causes = ui->causes;
	ui->causes = 0;

	ui->canvas = (struct canvas){ .pixels = buffer->pixels,
				      .width = buffer->width,
				      .height = buffer->height };
	canvas_clear(&ui->canvas, COLOR_BACKGROUND);

	ui->count = 0;
	ui->in_row = false;
	ui->cursor_x = PADDING;
	ui->cursor_y = PADDING;
	ui->acted = false;
	ui->in_frame = true;
	ui->config->frame(ui, ui->config->state);
	ui->in_frame = false;
	tiny_font_end_frame(
		ui->font); /* free the glyph workspace, keep the cache */

	if (ui->canvas.clipped) {
		misuse("ui_clip_begin",
		       "clip still active at the end of frame; call ui_clip_end");
	}
	if (ui->in_row) {
		misuse("ui_row_begin",
		       "row not closed at the end of frame; call ui_row_end");
	}

	/* A click on a widget that no longer exists is dropped. */
	ui->released = NO_WIDGET;
	memcpy(ui->last_rects, ui->rects,
	       sizeof ui->rects[0] * (size_t)ui->count);
	ui->last_count = ui->count;
	if (ui->debug) {
		unsigned later = ui->causes;
		ui->causes = causes;
		log_frame(ui, buffer);
		ui->causes = later;
	}

	/* The app may have changed state that widgets earlier in this frame
	 * already drew, so draw once more straight away. */
	if (ui->acted) {
		request_redraw(ui, CAUSE_ACTION);
	}

	/* Tell the compositor the buffer's logical size, so it isn't scaled
	 * again. Without a viewport, only whole-number scales are possible. */
	if (ui->viewport) {
		wp_viewport_set_destination(ui->viewport, ui->width,
					    ui->height);
	} else if (wl_surface_get_version(ui->surface) >= 3) {
		wl_surface_set_buffer_scale(ui->surface,
					    (int32_t)(ui->scale120 / 120));
	}
	wl_surface_attach(ui->surface, buffer->wl, 0, 0);
	wl_surface_damage_buffer(ui->surface, 0, 0, buffer->width,
				 buffer->height);
	wl_surface_commit(ui->surface);
	buffer->busy = true;
}

/* xdg-shell. */

static void wm_base_ping(void *data, struct xdg_wm_base *wm_base,
			 uint32_t serial)
{
	(void)data;
	xdg_wm_base_pong(wm_base, serial);
}

static const struct xdg_wm_base_listener wm_base_listener = {
	.ping = wm_base_ping
};

static void xdg_surface_configure(void *data, struct xdg_surface *xdg_surface,
				  uint32_t serial)
{
	struct ui *ui = data;

	xdg_surface_ack_configure(xdg_surface, serial);
	ui->configured = true;
	request_redraw(ui, CAUSE_CONFIGURE);
}

static const struct xdg_surface_listener xdg_surface_listener = {
	.configure = xdg_surface_configure,
};

static void toplevel_configure(void *data, struct xdg_toplevel *toplevel,
			       int32_t width, int32_t height,
			       struct wl_array *states)
{
	struct ui *ui = data;

	(void)toplevel;
	(void)states;
	/* 0 means the compositor leaves the size to us. */
	ui->width = width > 0 ? width : ui->config->width;
	ui->height = height > 0 ? height : ui->config->height;
}

static void toplevel_close(void *data, struct xdg_toplevel *toplevel)
{
	(void)toplevel;
	((struct ui *)data)->running = false;
}

static void toplevel_configure_bounds(void *data, struct xdg_toplevel *toplevel,
				      int32_t width, int32_t height)
{
	(void)data;
	(void)toplevel;
	(void)width;
	(void)height;
}

static void toplevel_wm_capabilities(void *data, struct xdg_toplevel *toplevel,
				     struct wl_array *capabilities)
{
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

static void pointer_enter(void *data, struct wl_pointer *pointer,
			  uint32_t serial, struct wl_surface *surface,
			  wl_fixed_t x, wl_fixed_t y)
{
	struct ui *ui = data;

	(void)pointer;
	(void)surface;
	if (ui->cursor_device) {
		wp_cursor_shape_device_v1_set_shape(
			ui->cursor_device, serial,
			WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_DEFAULT);
	}
	ui->pointer_inside = true;
	ui->pointer_x = wl_fixed_to_int(x);
	ui->pointer_y = wl_fixed_to_int(y);
	request_redraw(ui, CAUSE_POINTER);
}

static void pointer_leave(void *data, struct wl_pointer *pointer,
			  uint32_t serial, struct wl_surface *surface)
{
	struct ui *ui = data;

	(void)pointer;
	(void)serial;
	(void)surface;
	ui->pointer_inside = false;
	ui->pressed = NO_WIDGET;
	request_redraw(ui, CAUSE_POINTER);
}

static void pointer_motion(void *data, struct wl_pointer *pointer,
			   uint32_t time, wl_fixed_t x, wl_fixed_t y)
{
	struct ui *ui = data;

	(void)pointer;
	(void)time;
	ui->pointer_x = wl_fixed_to_int(x);
	ui->pointer_y = wl_fixed_to_int(y);
	request_redraw(ui, CAUSE_POINTER);
}

static void pointer_button(void *data, struct wl_pointer *pointer,
			   uint32_t serial, uint32_t time, uint32_t button,
			   uint32_t state)
{
	struct ui *ui = data;
	int id = widget_at(ui, ui->pointer_x, ui->pointer_y);

	(void)pointer;
	(void)serial;
	(void)time;
	if (button != BTN_LEFT) {
		return;
	}
	if (state == WL_POINTER_BUTTON_STATE_PRESSED) {
		ui->pressed = id;
	} else {
		if (id != NO_WIDGET && id == ui->pressed) {
			ui->released = id;
		}
		ui->pressed = NO_WIDGET;
	}
	request_redraw(ui, CAUSE_BUTTON);
}

static void pointer_axis(void *data, struct wl_pointer *pointer, uint32_t time,
			 uint32_t axis, wl_fixed_t value)
{
	(void)data;
	(void)pointer;
	(void)time;
	(void)axis;
	(void)value;
}

/* Seat version 5 sends these too; libwayland aborts if a listener is NULL. */
static void pointer_frame(void *data, struct wl_pointer *pointer)
{
	(void)data;
	(void)pointer;
}

static void pointer_axis_source(void *data, struct wl_pointer *pointer,
				uint32_t source)
{
	(void)data;
	(void)pointer;
	(void)source;
}

static void pointer_axis_stop(void *data, struct wl_pointer *pointer,
			      uint32_t time, uint32_t axis)
{
	(void)data;
	(void)pointer;
	(void)time;
	(void)axis;
}

static void pointer_axis_discrete(void *data, struct wl_pointer *pointer,
				  uint32_t axis, int32_t discrete)
{
	(void)data;
	(void)pointer;
	(void)axis;
	(void)discrete;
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

static void seat_capabilities(void *data, struct wl_seat *seat,
			      uint32_t capabilities)
{
	struct ui *ui = data;
	bool has_pointer = capabilities & WL_SEAT_CAPABILITY_POINTER;

	if (has_pointer && !ui->pointer) {
		ui->pointer = wl_seat_get_pointer(seat);
		wl_pointer_add_listener(ui->pointer, &pointer_listener, ui);
		if (ui->cursor_manager) {
			ui->cursor_device =
				wp_cursor_shape_manager_v1_get_pointer(
					ui->cursor_manager, ui->pointer);
		}
	} else if (!has_pointer && ui->pointer) {
		if (ui->cursor_device) {
			wp_cursor_shape_device_v1_destroy(ui->cursor_device);
			ui->cursor_device = NULL;
		}
		wl_pointer_release(ui->pointer);
		ui->pointer = NULL;
		ui->pointer_inside = false;
	}
}

static void seat_name(void *data, struct wl_seat *seat, const char *name)
{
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
			    uint32_t version)
{
	struct ui *ui = data;

	if (strcmp(interface, wl_compositor_interface.name) == 0) {
		/* Version 6 sends the preferred integer scale. */
		ui->compositor = wl_registry_bind(registry, name,
						  &wl_compositor_interface,
						  version < 6 ? version : 6);
	} else if (strcmp(interface, wp_viewporter_interface.name) == 0) {
		ui->viewporter = wl_registry_bind(registry, name,
						  &wp_viewporter_interface, 1);
	} else if (strcmp(interface,
			  wp_fractional_scale_manager_v1_interface.name) == 0) {
		ui->scale_manager = wl_registry_bind(
			registry, name,
			&wp_fractional_scale_manager_v1_interface, 1);
	} else if (strcmp(interface, wl_shm_interface.name) == 0) {
		ui->shm =
			wl_registry_bind(registry, name, &wl_shm_interface, 1);
	} else if (strcmp(interface, wl_seat_interface.name) == 0 &&
		   !ui->seat) {
		ui->seat = wl_registry_bind(registry, name, &wl_seat_interface,
					    version < 5 ? version : 5);
		wl_seat_add_listener(ui->seat, &seat_listener, ui);
	} else if (strcmp(interface, xdg_wm_base_interface.name) == 0) {
		ui->wm_base = wl_registry_bind(registry, name,
					       &xdg_wm_base_interface, 1);
		xdg_wm_base_add_listener(ui->wm_base, &wm_base_listener, ui);
	} else if (strcmp(interface,
			  wp_cursor_shape_manager_v1_interface.name) == 0) {
		ui->cursor_manager = wl_registry_bind(
			registry, name, &wp_cursor_shape_manager_v1_interface,
			1);
	}
}

static void registry_global_remove(void *data, struct wl_registry *registry,
				   uint32_t name)
{
	(void)data;
	(void)registry;
	(void)name;
}

static const struct wl_registry_listener registry_listener = {
	.global = registry_global,
	.global_remove = registry_global_remove,
};

/* Run. */

static void cleanup(struct ui *ui)
{
	tiny_font_close(ui->font);
	for (int i = 0; i < BUFFERS; i++) {
		buffer_destroy(&ui->buffers[i]);
	}
	if (ui->toplevel) {
		xdg_toplevel_destroy(ui->toplevel);
	}
	if (ui->xdg_surface) {
		xdg_surface_destroy(ui->xdg_surface);
	}
	if (ui->fractional_scale) {
		wp_fractional_scale_v1_destroy(ui->fractional_scale);
	}
	if (ui->viewport) {
		wp_viewport_destroy(ui->viewport);
	}
	if (ui->surface) {
		wl_surface_destroy(ui->surface);
	}
	if (ui->scale_manager) {
		wp_fractional_scale_manager_v1_destroy(ui->scale_manager);
	}
	if (ui->viewporter) {
		wp_viewporter_destroy(ui->viewporter);
	}
	if (ui->cursor_device) {
		wp_cursor_shape_device_v1_destroy(ui->cursor_device);
	}
	if (ui->pointer) {
		wl_pointer_release(ui->pointer);
	}
	if (ui->cursor_manager) {
		wp_cursor_shape_manager_v1_destroy(ui->cursor_manager);
	}
	if (ui->seat) {
		wl_seat_release(ui->seat);
	}
	if (ui->wm_base) {
		xdg_wm_base_destroy(ui->wm_base);
	}
	if (ui->shm) {
		wl_shm_destroy(ui->shm);
	}
	if (ui->compositor) {
		wl_compositor_destroy(ui->compositor);
	}
	if (ui->registry) {
		wl_registry_destroy(ui->registry);
	}
	if (ui->display) {
		wl_display_disconnect(ui->display);
	}
}

static bool check_config(const struct swan_config *config)
{
	if (!config) {
		fail("swan_run: config is NULL; pass a struct swan_config");
		return false;
	}
	if (!config->frame) {
		fail("swan_run: config.frame is NULL; set it to your frame function");
		return false;
	}
	if (config->width <= 0 || config->height <= 0) {
		fail("swan_run: config.width and config.height must be positive (got %d x %d)",
		     config->width, config->height);
		return false;
	}
	if (config->poll && config->poll_ms <= 0) {
		fail("swan_run: config.poll is set but config.poll_ms is %d; set how often to poll, "
		     "such as 1000",
		     config->poll_ms);
		return false;
	}
	if (!config->poll && config->poll_ms != 0) {
		fail("swan_run: config.poll_ms is set but config.poll is NULL; set your poll "
		     "function or leave poll_ms at 0");
		return false;
	}
	return true;
}

static bool wayland_connect(struct ui *ui)
{
	ui->display = wl_display_connect(NULL);
	if (!ui->display) {
		fail("can't connect to a Wayland display; is WAYLAND_DISPLAY set?");
		return false;
	}
	ui->registry = wl_display_get_registry(ui->display);
	wl_registry_add_listener(ui->registry, &registry_listener, ui);
	/* One roundtrip for the globals, one for the seat's capabilities. */
	wl_display_roundtrip(ui->display);
	wl_display_roundtrip(ui->display);

	const char *missing = !ui->compositor ? "wl_compositor" :
			      !ui->shm	      ? "wl_shm" :
			      !ui->wm_base    ? "xdg_wm_base" :
						NULL;
	if (missing) {
		fail("the compositor doesn't offer %s", missing);
		return false;
	}
	return true;
}

/* Scale. */

static void set_scale(struct ui *ui, unsigned scale120)
{
	if (scale120 == 0 || scale120 == ui->scale120) {
		return;
	}
	ui->scale120 = scale120;
	tiny_font_set_size(ui->font, TEXT_SIZE * 64 * scale120 / 120);
	if (ui->debug) {
		fprintf(stderr, "swan: scale %.3fx\n", scale120 / 120.0);
	}
	request_redraw(ui, CAUSE_CONFIGURE);
}

static void fractional_preferred_scale(void *data,
				       struct wp_fractional_scale_v1 *scale,
				       uint32_t scale120)
{
	(void)scale;
	set_scale(data, scale120);
}

static const struct wp_fractional_scale_v1_listener fractional_scale_listener = {
	.preferred_scale = fractional_preferred_scale,
};

static void surface_enter(void *data, struct wl_surface *surface,
			  struct wl_output *output)
{
	(void)data;
	(void)surface;
	(void)output;
}

static void surface_leave(void *data, struct wl_surface *surface,
			  struct wl_output *output)
{
	(void)data;
	(void)surface;
	(void)output;
}

/* Whole-number scale, used only when fractional scaling isn't available. */
static void surface_preferred_buffer_scale(void *data,
					   struct wl_surface *surface,
					   int32_t factor)
{
	struct ui *ui = data;

	(void)surface;
	if (!ui->fractional_scale && factor > 0 && factor <= 16) {
		set_scale(ui, (unsigned)factor * 120);
	}
}

static void surface_preferred_buffer_transform(void *data,
					       struct wl_surface *surface,
					       uint32_t transform)
{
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

static void open_window(struct ui *ui)
{
	const char *name = ui->config->name ? ui->config->name : "swan";

	ui->surface = wl_compositor_create_surface(ui->compositor);
	wl_surface_add_listener(ui->surface, &surface_listener, ui);
	/* Fractional scaling needs both protocols: one reports the scale, the
	 * other lets a larger buffer cover the same logical size. */
	if (ui->viewporter && ui->scale_manager) {
		ui->viewport =
			wp_viewporter_get_viewport(ui->viewporter, ui->surface);
		ui->fractional_scale =
			wp_fractional_scale_manager_v1_get_fractional_scale(
				ui->scale_manager, ui->surface);
		wp_fractional_scale_v1_add_listener(
			ui->fractional_scale, &fractional_scale_listener, ui);
	}
	ui->xdg_surface = xdg_wm_base_get_xdg_surface(ui->wm_base, ui->surface);
	xdg_surface_add_listener(ui->xdg_surface, &xdg_surface_listener, ui);
	ui->toplevel = xdg_surface_get_toplevel(ui->xdg_surface);
	xdg_toplevel_add_listener(ui->toplevel, &toplevel_listener, ui);
	xdg_toplevel_set_title(ui->toplevel, name);
	xdg_toplevel_set_app_id(ui->toplevel, name);
	wl_surface_commit(ui->surface);
}

/* Call the app's poll on its own fixed schedule, which redraws for input
 * don't move. If poll reports a change, redraw. */
static void run_poll(struct ui *ui)
{
	int64_t now = now_ms();

	if (ui->next_poll < 0 || now < ui->next_poll) {
		return;
	}
	ui->next_poll += ui->config->poll_ms;
	if (ui->next_poll <= now) {
		/* Fell behind (a slow poll, or the machine slept): don't catch
		 * up with a burst of calls. */
		ui->next_poll = now + ui->config->poll_ms;
	}
	if (ui->config->poll(ui->config->state)) {
		request_redraw(ui, CAUSE_POLL);
	}
}

/* Wait for Wayland events or the redraw timer, then dispatch. */
static bool wait_and_dispatch(struct ui *ui)
{
	while (wl_display_prepare_read(ui->display) != 0) {
		if (wl_display_dispatch_pending(ui->display) < 0) {
			return false;
		}
	}
	wl_display_flush(ui->display);

	int timeout = -1;
	if (ui->next_poll >= 0) {
		int64_t left = ui->next_poll - now_ms();
		timeout = left < 0 ? 0 : (int)left;
	}

	struct pollfd fd = { .fd = wl_display_get_fd(ui->display),
			     .events = POLLIN };
	int ready = poll(&fd, 1, timeout);
	if (ready > 0) {
		if (wl_display_read_events(ui->display) < 0) {
			return false;
		}
	} else {
		wl_display_cancel_read(ui->display);
		if (ready < 0 && errno != EINTR) {
			fail("poll failed: %s", strerror(errno));
			return false;
		}
	}
	if (wl_display_dispatch_pending(ui->display) < 0) {
		return false;
	}

	run_poll(ui);
	return true;
}

int swan_run(const struct swan_config *config)
{
	if (!check_config(config)) {
		return 1;
	}

	struct ui *ui = calloc(1, sizeof *ui);
	if (!ui) {
		fail("out of memory");
		return 1;
	}
	ui->config = config;
	ui->width = config->width;
	ui->height = config->height;
	ui->scale120 = 120;
	ui->next_poll = -1;
	ui->pressed = NO_WIDGET;
	ui->released = NO_WIDGET;
	ui->running = true;
	const char *debug = getenv("SWAN_DEBUG");
	ui->debug = debug && *debug && strcmp(debug, "0") != 0;

	int status = 0;
	ui->font = tiny_font_open(font_default_data, font_default_size);
	if (!ui->font || !tiny_font_set_size(ui->font, TEXT_SIZE * 64)) {
		fail("the built-in font is missing or corrupt; rebuild swan");
		status = 1;
		goto done;
	}
	if (!wayland_connect(ui)) {
		status = 1;
		goto done;
	}
	open_window(ui);

	/* Poll once before the first frame, so frame starts from real state. */
	if (config->poll) {
		config->poll(config->state);
		ui->next_poll = now_ms() + config->poll_ms;
	}

	while (ui->running) {
		if (ui->configured && ui->needs_redraw) {
			redraw(ui);
		}
		if (!wait_and_dispatch(ui)) {
			fail("lost the connection to the compositor");
			status = 1;
			break;
		}
	}

done:
	cleanup(ui);
	free(ui);
	return status;
}
