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
 * For now: a regular window, labels, boxes, buttons and rows, with text in the
 * built-in font (JetBrains Mono Nerd Font, 14 px). */
#ifndef SWAN_H
#define SWAN_H

#include <stdbool.h>
#include <stdint.h>

struct ui;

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

#endif
