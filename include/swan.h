/* swan: small Wayland panels in plain C.
 *
 * A panel is a state struct and two functions:
 *
 * - poll reads the system (the time, a battery level, ...) into the state on a
 *   fixed schedule, and returns true if anything changed.
 * - frame draws the state with widget calls. It runs after input, and after
 *   poll reports a change. It should only read the state, not the system.
 *
 * Widgets return true when the user acted on them, so frame can change the
 * state directly.
 *
 * Two ways to put things on screen:
 *
 * - Widgets: labels, buttons, and ready-made components such as ui_battery.
 * - Your own components: claim a space with ui_space, then draw inside it with
 *   ui_fill and ui_text. The shipped components are built exactly this way.
 *
 * All positions and sizes are logical pixels; swan handles display scaling.
 * Text uses the built-in font (JetBrains Mono Nerd Font, 14 px). */
#ifndef SWAN_H
#define SWAN_H

#include <stdbool.h>
#include <stdint.h>

struct ui;

/* A rectangle in logical pixels. */
struct ui_rect {
	int x, y, w, h;
};

/* The height of labels and buttons, so custom components can line up with
 * them in a row. */
#define UI_ROW_HEIGHT 32

struct swan_config {
	const char *name; /* window title and app id */
	int width, height; /* logical pixels, chosen by the app */
	void *state; /* passed to poll and frame */
	void (*frame)(struct ui *ui, void *state);

	/* Optional. Called once before the first frame, then every poll_ms
	 * milliseconds. Return true if the state changed and needs drawing. */
	bool (*poll)(void *state);
	int poll_ms;
};

/* Open the window and run until it is closed. Returns 0 on a clean exit, or
 * nonzero after printing why it could not start. */
int swan_run(const struct swan_config *config);

/* Layout: widgets stack top to bottom. A row puts the widgets between the
 * begin and end calls side by side. Rows don't nest. */
void ui_row_begin(struct ui *ui);
void ui_row_end(struct ui *ui);

/* A line of UTF-8 text. */
void ui_label(struct ui *ui, const char *text);

/* A coloured square. argb is 0xAARRGGBB; use 0xff for opaque. */
void ui_box(struct ui *ui, uint32_t argb);

/* A button labelled with text. Returns true on the frame after it was clicked.
 * Buttons are told apart by call order, so keep the order of widgets stable
 * between frames. */
bool ui_button(struct ui *ui, const char *text);

/* Ready-made components. */

/* A battery icon filled to percent (0 to 100): green when charging, yellow
 * below 30%, red below 15%. */
void ui_battery(struct ui *ui, int percent, bool charging);

/* Building blocks for your own components. */

/* Claim w x h logical pixels at the next spot in the layout, and return where
 * they are. Draw inside the returned rectangle. */
struct ui_rect ui_space(struct ui *ui, int w, int h);

/* Fill r with argb (0xAARRGGBB, straight alpha). radius rounds the corners;
 * a radius of half the height or more makes a pill. 0 gives square corners. */
void ui_fill(struct ui *ui, struct ui_rect r, int radius, uint32_t argb);

/* Between these calls, drawing only shows inside r, with corners rounded to
 * radius: for example, a level fill that stays inside a pill. Clips don't
 * nest, and must end before the frame does. */
void ui_clip_begin(struct ui *ui, struct ui_rect r, int radius);
void ui_clip_end(struct ui *ui);

/* Draw a line of UTF-8 text with its top-left corner at (x, y). */
void ui_text(struct ui *ui, int x, int y, const char *text, uint32_t argb);

/* The size of a line of text, for centring it. */
int ui_text_width(struct ui *ui, const char *text);
int ui_text_height(struct ui *ui);

#endif
