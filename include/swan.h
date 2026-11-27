/* swan: small Wayland panels in plain C.
 *
 * A panel is a state struct and two functions:
 *
 * - poll reads the system (the time, a battery level, ...) into the state on a
 *   fixed schedule, and returns true if anything changed.
 * - draw shows the state with widget calls. It runs after input, and after
 *   poll reports a change. It should only read the state, not the system.
 *
 * Widgets return true when the user acted on them, so draw can change the
 * state directly.
 *
 * Two ways to put things on screen:
 *
 * - Widgets: labels, buttons, and ready-made components such as swan_battery.
 * - Your own components: claim a space with swan_space, then draw inside it with
 *   swan_fill and swan_text. The shipped components are built exactly this way.
 *
 * All positions and sizes are logical pixels; swan handles display scaling.
 * Text uses the built-in font (JetBrains Mono Nerd Font, 14 px). */
#ifndef SWAN_H
#define SWAN_H

#include <stdbool.h>
#include <stdint.h>

struct swan_ui;

/* A rectangle in logical pixels. */
struct swan_rect {
	int x, y, w, h;
};

/* The height of labels and buttons, so custom components can line up with
 * them in a row. */
#define SWAN_ROW_HEIGHT 32

/* What swan runs: the app's state and functions, and its window. */
struct swan_app {
	const char *name; /* window title and app id; "swan" if NULL */
	/* Optional, in logical pixels: 0 means 400 x 300. A compositor that
	 * tiles windows, such as Hyprland, picks the size itself. */
	int width, height;
	void *state; /* passed to poll and draw; may be NULL */
	void (*draw)(struct swan_ui *ui, void *state); /* required */

	/* Optional. Called once before the first draw, then every poll_ms
	 * milliseconds. Return true if the state changed and needs drawing. */
	bool (*poll)(void *state);
	int poll_ms;
};

/* Open the window and run until it is closed. Returns 0 on a clean exit, or
 * nonzero after printing why it could not start. */
int swan_run(const struct swan_app *app);

/* Layout: widgets stack top to bottom. A row puts the widgets between the
 * begin and end calls side by side. Rows don't nest. */
void swan_row_begin(struct swan_ui *ui);
void swan_row_end(struct swan_ui *ui);

/* A line of UTF-8 text. */
void swan_label(struct swan_ui *ui, const char *text);

/* A coloured square. argb is 0xAARRGGBB; use 0xff for opaque. */
void swan_box(struct swan_ui *ui, uint32_t argb);

/* A button labelled with text. Returns true on the frame after it was clicked.
 * Buttons are told apart by call order, so keep the order of widgets stable
 * between frames. */
bool swan_button(struct swan_ui *ui, const char *text);

/* Ready-made components. */

/* A battery icon filled to percent (0 to 100): green when charging, yellow
 * below 30%, red below 15%. */
void swan_battery(struct swan_ui *ui, int percent, bool charging);

/* Building blocks for your own components. */

/* Claim w x h logical pixels at the next spot in the layout, and return where
 * they are. Draw inside the returned rectangle. */
struct swan_rect swan_space(struct swan_ui *ui, int w, int h);

/* Fill r with argb (0xAARRGGBB, straight alpha). radius rounds the corners;
 * a radius of half the height or more makes a pill. 0 gives square corners. */
void swan_fill(struct swan_ui *ui, struct swan_rect r, int radius,
	       uint32_t argb);

/* Between these calls, drawing only shows inside r, with corners rounded to
 * radius: for example, a level fill that stays inside a pill. Clips don't
 * nest, and must end before the frame does. */
void swan_clip_begin(struct swan_ui *ui, struct swan_rect r, int radius);
void swan_clip_end(struct swan_ui *ui);

/* Draw a line of UTF-8 text with its top-left corner at (x, y). */
void swan_text(struct swan_ui *ui, int x, int y, const char *text,
	       uint32_t argb);

/* The size of a line of text, for centring it. */
int swan_text_width(struct swan_ui *ui, const char *text);
int swan_text_height(struct swan_ui *ui);

#endif
