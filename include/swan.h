/* swan: small Wayland panels and apps in plain C.
 *
 * An app is a state struct and two functions:
 *
 * - poll reads the system (the time, a battery level, ...) into the state on a
 *   fixed schedule, and returns true if anything changed.
 * - draw shows the state with widget calls. It runs after input, and after
 *   poll reports a change. It should only read the state, not the system.
 *
 * Widgets return true when the user acted on them, so draw can change the
 * state directly.
 *
 * Layout works like Tailwind's flexbox utilities, and colours like DaisyUI's
 * theme colours:
 *
 *     swan_row(ui, SWAN_P(2), SWAN_BG(SWAN_BASE_200), SWAN_ROUNDED_LG) {
 *       swan_label(ui, "Hello");
 *       swan_spacer(ui);
 *       if (swan_button(ui, "OK", SWAN_BG(SWAN_PRIMARY))) ...
 *     }
 *
 * Every widget and container takes optional styles after its required
 * arguments. Styles are SWAN_* values; anything else is a compile error.
 * When a style is given twice, the last one wins.
 *
 * W, H, P, PX, PY and GAP use Tailwind 4 units (4 logical pixels each).
 * SWAN_PX(1.5) pads both sides by 6 px. Append _PX for logical pixels,
 * e.g. SWAN_W_PX(70). Window and drawing coordinates stay in logical pixels.
 * Text uses the built-in font
 * (JetBrains Mono Nerd Font). */
#ifndef SWAN_SWAN_H
#define SWAN_SWAN_H

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

struct swan_ui;

/* A rectangle in logical pixels. */
struct swan_rect {
	int x, y, w, h;
};

/* The height of a default button, so custom components can line up. */
#define SWAN_ROW_HEIGHT 32

/* Theme colours. Use these, not raw colours, and the app follows the theme.
 * Each background colour has a matching _CONTENT colour for text on it;
 * swan uses it automatically for anything inside SWAN_BG(colour). */
enum swan_color {
	SWAN_PRIMARY,
	SWAN_PRIMARY_CONTENT,
	SWAN_SECONDARY,
	SWAN_SECONDARY_CONTENT,
	SWAN_ACCENT,
	SWAN_ACCENT_CONTENT,
	SWAN_NEUTRAL,
	SWAN_NEUTRAL_CONTENT,
	SWAN_BASE_100, /* the window */
	SWAN_BASE_200, /* raised: cards, panels */
	SWAN_BASE_300, /* raised further, wells, borders */
	SWAN_BASE_CONTENT,
	SWAN_INFO,
	SWAN_INFO_CONTENT,
	SWAN_SUCCESS,
	SWAN_SUCCESS_CONTENT,
	SWAN_WARNING,
	SWAN_WARNING_CONTENT,
	SWAN_ERROR,
	SWAN_ERROR_CONTENT,
	SWAN_MUTED, /* theme colour for secondary text, akin to text-base-content/60 */
	SWAN_COLOR_COUNT
};

/* A theme: a colour for each enum swan_color (0xAARRGGBB) and the corner
 * radius of buttons. Built in: "dark" (the default), "light", "nord",
 * "dracula", "catppuccin", "latte", "gruvbox", "solarized", "tokyo-night",
 * "rose-pine", "everforest" and "synthwave"; swan_theme_at lists them. */
struct swan_theme {
	const char *name;
	uint32_t colors[SWAN_COLOR_COUNT];
	int radius;
};

/* What swan runs: the app's state and functions, and its window. */
struct swan_app {
	const char *
		name; /* window title and app id; defaults to the executable name */
	/* Logical pixels. Each zero dimension fits the initial content after
	 * poll. Set a size for content that grows later. Tiling compositors
	 * may choose another size. */
	int width, height;
	void *state; /* passed to poll and draw; may be NULL */
	void (*draw)(struct swan_ui *ui,
		     void *state); /* NULL shows the name in a box */

	/* Optional. Called once before the first draw, then every poll_ms
	 * milliseconds. Return true if the state changed and needs drawing. */
	bool (*poll)(void *state);
	int poll_ms;

	/* Optional: a built-in theme by name, or your own theme. The
	 * SWAN_THEME environment variable overrides both, so users can pick a
	 * theme without rebuilding. */
	const char *theme;
	const struct swan_theme *custom_theme;
};

/* Open the window and run until it is closed. Returns 0 on a clean exit, or
 * nonzero on error. SWAN_SHOT=out.png renders the initial content without
 * Wayland and exits. SWAN_SHOT_SCALE and SWAN_SHOT_POLLS default to 1. */
int swan_run(const struct swan_app *app);

/* Current window bounds in logical pixels, including root padding.
 * During initial measurement, dimensions that fit the content are zero.
 * draw runs again with the actual size before painting. */
struct swan_rect swan_window_rect(struct swan_ui *ui);

#ifdef SWAN_BACKDROP
/* Draw the window contents behind a non-interactive overlay. Call first in
 * draw. Input is blocked for this frame. Subsequent swan_fill and swan_text
 * calls use window coordinates, even if draw ended with swan_space. */
void swan_backdrop(struct swan_ui *ui, void (*draw)(struct swan_ui *, void *),
		   void *state);
#endif

/* Styles. */

/* Size. Without these, things take their natural size. */
#define SWAN_W_PX(n) SWAN__STYLE(SWAN__W, (n), 0)
#define SWAN_W(n) SWAN_W_PX(4.0f * (float)(n))
#define SWAN_H_PX(n) SWAN__STYLE(SWAN__H, (n), 0)
#define SWAN_H(n) SWAN_H_PX(4.0f * (float)(n))
#define SWAN_W_FULL SWAN__STYLE(SWAN__W_FULL, 0, 0) /* parent's full width */
#define SWAN_H_FULL SWAN__STYLE(SWAN__H_FULL, 0, 0)

/* Space. Rows and columns have an 8 px gap between children by default and
 * no padding; SWAN_GAP(0) removes the gap. */
#define SWAN_P_PX(n) SWAN__STYLE(SWAN__P, (n), 0)
#define SWAN_P(n) SWAN_P_PX(4.0f * (float)(n))
#define SWAN_PX_PX(n) SWAN__STYLE(SWAN__PX, (n), 0)
#define SWAN_PX(n) SWAN_PX_PX(4.0f * (float)(n)) /* left and right */
#define SWAN_PY_PX(n) SWAN__STYLE(SWAN__PY, (n), 0)
#define SWAN_PY(n) SWAN_PY_PX(4.0f * (float)(n)) /* top and bottom */
#define SWAN_GAP_PX(n) SWAN__STYLE(SWAN__GAP, (n), 0)
#define SWAN_GAP(n) SWAN_GAP_PX(4.0f * (float)(n))

/* Scroll a column vertically when its children overflow. Give the column
 * a height or SWAN_FLEX_1 in a bounded column. Wheel and touchpad input
 * follow the pointer. Drag the thumb or click its track to page. The offset
 * follows the column's identity. Change its swan_key to start at the top. */
#define SWAN_OVERFLOW_Y_AUTO SWAN__STYLE(SWAN__OVERFLOW_Y_AUTO, 1, 0)

/* Reuse a row or column's pixels until its uint32_t version changes.
 * Keep drawing inside its bounds. Nested versions invalidate independently.
 * draw, layout and button handling still run every frame. */
#define SWAN_CACHE(version) SWAN__STYLE(SWAN__CACHE, 0, (version))

/* Flex. GROW shares a container's spare room in proportion to n. FLEX_1
 * starts from zero and grows by 1, so FLEX_1 siblings get equal sizes. A
 * container only has spare room when it is bigger than its contents: give it
 * a size, W_FULL or GROW in its own parent. */
#define SWAN_GROW(n) SWAN__STYLE(SWAN__GROW, (n), 0)
#define SWAN_FLEX_1 SWAN__STYLE(SWAN__FLEX_1, 1, 0)

/* Alignment, on rows and columns. JUSTIFY works along the direction (left to
 * right in a row), ITEMS across it. As in Tailwind, items stretch across by
 * default: in a row, children are as tall as the row, with text at the top;
 * in a column, as wide. Bars, graphs and custom spaces keep their own size.
 * Use SWAN_ITEMS_CENTER to line up a row of mixed heights, such as a label
 * next to a button. */
#define SWAN_JUSTIFY_START SWAN__STYLE(SWAN__JUSTIFY, 0, 0)
#define SWAN_JUSTIFY_CENTER SWAN__STYLE(SWAN__JUSTIFY, 1, 0)
#define SWAN_JUSTIFY_END SWAN__STYLE(SWAN__JUSTIFY, 2, 0)
#define SWAN_JUSTIFY_BETWEEN SWAN__STYLE(SWAN__JUSTIFY, 3, 0)
#define SWAN_ITEMS_START SWAN__STYLE(SWAN__ITEMS, 0, 0)
#define SWAN_ITEMS_CENTER SWAN__STYLE(SWAN__ITEMS, 1, 0)
#define SWAN_ITEMS_END SWAN__STYLE(SWAN__ITEMS, 2, 0)
#define SWAN_ITEMS_STRETCH SWAN__STYLE(SWAN__ITEMS, 4, 0)
#define SWAN_CENTER SWAN__STYLE(SWAN__CENTER, 1, 0) /* both ways */

/* Colour. Text inside a background uses that background's _CONTENT colour
 * unless SWAN_TEXT says otherwise; SWAN_TEXT on a row or column applies to
 * everything inside it. The _RGB forms take 0xRRGGBB and ignore the theme. */
#define SWAN_BG(color) SWAN__STYLE(SWAN__BG, (color), 0)
#define SWAN_TEXT(color) SWAN__STYLE(SWAN__TEXT, (color), 0)
#define SWAN_BG_RGB(rgb) SWAN__STYLE(SWAN__BG_RGB, 0, (rgb))
#define SWAN_TEXT_RGB(rgb) SWAN__STYLE(SWAN__TEXT_RGB, 0, (rgb))

/* Tailwind 4 radii, or SWAN_ROUNDED(n) in logical pixels. */
#define SWAN_ROUNDED(n) SWAN__STYLE(SWAN__ROUNDED, (n), 0)
#define SWAN_ROUNDED_XS SWAN_ROUNDED(2)
#define SWAN_ROUNDED_SM SWAN_ROUNDED(4)
#define SWAN_ROUNDED_MD SWAN_ROUNDED(6)
#define SWAN_ROUNDED_LG SWAN_ROUNDED(8)
#define SWAN_ROUNDED_XL SWAN_ROUNDED(12)
#define SWAN_ROUNDED_2XL SWAN_ROUNDED(16)
#define SWAN_ROUNDED_3XL SWAN_ROUNDED(24)
#define SWAN_ROUNDED_4XL SWAN_ROUNDED(32)
#define SWAN_ROUNDED_FULL SWAN__STYLE(SWAN__ROUNDED, 9999, 0) /* a pill */
#define SWAN_FONT_BOLD SWAN__STYLE(SWAN__BOLD, 1, 0)
/* Where text sits in its box: labels default to the left, buttons to the
 * centre. Labels only show a difference when they're wider than their
 * text (W_FULL, a fixed W, or stretched in a column). */
#define SWAN_TEXT_LEFT SWAN__STYLE(SWAN__TEXT_ALIGN, 1, 0)
#define SWAN_TEXT_CENTER SWAN__STYLE(SWAN__TEXT_ALIGN, 2, 0)
#define SWAN_TEXT_RIGHT SWAN__STYLE(SWAN__TEXT_ALIGN, 3, 0)
/* Labels default to SM (14 px). */
#define SWAN_TEXT_XS SWAN__STYLE(SWAN__TEXT_SIZE, 12, 0)
#define SWAN_TEXT_SM SWAN__STYLE(SWAN__TEXT_SIZE, 14, 0)
#define SWAN_TEXT_BASE SWAN__STYLE(SWAN__TEXT_SIZE, 16, 0)
#define SWAN_TEXT_LG SWAN__STYLE(SWAN__TEXT_SIZE, 18, 0)
#define SWAN_TEXT_XL SWAN__STYLE(SWAN__TEXT_SIZE, 20, 0)
#define SWAN_TEXT_2XL SWAN__STYLE(SWAN__TEXT_SIZE, 24, 0)

/* Widget sizes and variants: buttons and progress bars. A size sets height,
 * padding and text size together. Swan uses compact heights in px
 * (small/default/large): buttons and inputs 24/32/40, progress 6/8/12. */
#define SWAN_SM SWAN__STYLE(SWAN__SIZE, 0, 0)
#define SWAN_LG SWAN__STYLE(SWAN__SIZE, 2, 0)
#define SWAN_OUTLINE SWAN__STYLE(SWAN__VARIANT, 1, 0)
#define SWAN_GHOST SWAN__STYLE(SWAN__VARIANT, 2, 0)
/* A disabled button keeps its size, looks muted and ignores hover and clicks. */
#define SWAN_DISABLED(condition) SWAN__STYLE(SWAN__DISABLED, !!(condition), 0)

/* Layout: rows put children side by side, columns stack them. They nest.
 * The window itself is a column with 8 px padding.
 *
 *     swan_row(ui, SWAN_GAP(1)) {
 *       swan_label(ui, "Hello");
 *     }
 *
 * swan_row and swan_col open the container, run the block once, then close
 * it: a for loop that runs once, like list_for_each in Wayland and kernel
 * code. return, break or goto inside the block skip the close, so to leave
 * early, close it first:
 *
 *     swan_row(ui) {
 *       if (!data) {
 *         swan_row_end(ui);
 *         return;
 *       }
 *       ...
 *     }
 *
 * swan stops at the end of draw if a row or column is left open. */
#define swan_row(...)                                                     \
	for (int SWAN__ONCE = (SWAN__CALL2(swan_row_begin_at, SWAN__SITE, \
					   __VA_ARGS__, ),                \
			       0);                                        \
	     SWAN__ONCE < 1;                                              \
	     SWAN__ONCE = 1, swan_row_end(SWAN__FIRST(__VA_ARGS__, )))
#define swan_col(...)                                                     \
	for (int SWAN__ONCE = (SWAN__CALL2(swan_col_begin_at, SWAN__SITE, \
					   __VA_ARGS__, ),                \
			       0);                                        \
	     SWAN__ONCE < 1;                                              \
	     SWAN__ONCE = 1, swan_col_end(SWAN__FIRST(__VA_ARGS__, )))

/* Give a repeated item a stable uint64_t key, unique within its parent.
 * This groups its widgets without affecting layout. Like a row, close it
 * with swan_key_end(ui) before leaving early via return, break or goto. */
#define swan_key(ui, key)                                       \
	for (int SWAN__ONCE = (swan_key_begin((ui), (key)), 0); \
	     SWAN__ONCE < 1; SWAN__ONCE = 1, swan_key_end(ui))
void swan_key_begin(struct swan_ui *ui, uint64_t key);
void swan_key_end(struct swan_ui *ui);

/* Close the open row or column: only to leave a block early (see above). */
void swan_row_end(struct swan_ui *ui);
void swan_col_end(struct swan_ui *ui);

/* Empty space that takes the spare room in a row or column: put one between
 * things to push them apart. */
void swan_spacer(struct swan_ui *ui);

/* Widgets. */

/* A line of UTF-8 text. */
#define swan_label(...) SWAN__CALL2(swan_label_with, __VA_ARGS__, )

/* A button labelled with text. Returns true on the frame after it was clicked.
 * Identity follows the source file and line within the enclosing scopes.
 * Repeated calls at one site use occurrence order. Wrap each item in
 * swan_key(ui, item.id) if that order can change, including in helpers. */
#define swan_button(...) SWAN__CALL3(swan_button_at, SWAN__SITE, __VA_ARGS__, )

/* Single-line UTF-8 editor. Pass a writable, NUL-terminated string and
 * its capacity in bytes including the terminator. Returns true on edit.
 * The buffer is borrowed only for the duration of the call. */
#define swan_input(...) SWAN__INPUT(SWAN__SITE, __VA_ARGS__, )
/* Focus the first marked input on the initial frame. Later frames leave
 * focus to the user, even after Escape clears it. */
#define SWAN_AUTOFOCUS SWAN__STYLE(SWAN__AUTOFOCUS, 1, 0)
/* Did Enter land in the most recent swan_input this frame? */
bool swan_input_submitted(struct swan_ui *ui);

/* A bar filled to percent (0 to 100), SWAN_BG(colour) for the fill. */
#define swan_progress(...) SWAN__CALL2(swan_progress_with, __VA_ARGS__, )

/* Ready-made components. */

/* A bar graph of count values (0 to 100), oldest first, SWAN_BG(colour) for
 * the bars. SWAN_DOTTED draws levels on a grid of dots, using the peak
 * when samples share a column. 160 x 48 unless sized. */
#define swan_graph(...) SWAN__CALL3(swan_graph_with, __VA_ARGS__, )

/* SWAN_DOTTED draws a grid of dots. For waveforms, SWAN_FILLED mirrors each column's
 * peak about zero. Combine them for a dotted peak envelope. */
#define SWAN_DOTTED SWAN__STYLE(SWAN__DOTTED, 1, 0)
#define SWAN_FILLED SWAN__STYLE(SWAN__FILLED, 1, 0)

/* A waveform of count audio samples (-1 to 1) around a centre line, each
 * column spanning its samples' min to max. SWAN_BG(colour) for the wave.
 * 160 x 48 unless sized. Any length works; it's reduced as it's called. */
#define swan_waveform(...) SWAN__CALL3(swan_waveform_with, __VA_ARGS__, )

/* A battery icon filled to percent (0 to 100): SUCCESS when charging,
 * WARNING below 30%, ERROR below 15%. */
void swan_battery(struct swan_ui *ui, int percent, bool charging);

/* Building blocks for your own components. */

/* Claim w x h logical pixels at the next spot in the layout. Returns the
 * space as { 0, 0, w, h }: drawing calls that follow are relative to its
 * top-left corner, until the next widget or container. */
struct swan_rect swan_space(struct swan_ui *ui, int w, int h);

/* For components that need their final size. Width and height on the
 * drawing are natural logical sizes. The paint callback gets a temporary
 * canvas in physical pixels, with the origin at the component's top left.
 * color is SWAN_BG (default PRIMARY), content the parent's text colour,
 * and track the theme's SWAN_BASE_300. */
struct swan_canvas {
	int width, height;
	uint32_t color, content, track;
};

struct swan_drawing {
	int width, height;
	void (*paint)(const struct swan_canvas *, const void *data,
		      size_t bytes);
	const void *data;
	size_t bytes;
};

/* Pass a pointer to a drawing, then optional styles. Swan copies bytes of
 * data immediately (not objects reached through pointers). Paint only with
 * swan_canvas_fill. A cached frame may call paint zero or several times. */
#define swan_custom(...) SWAN__CALL2(swan_custom_with, __VA_ARGS__, )

/* Fill a local rectangle in physical pixels, clipped to the canvas. */
void swan_canvas_fill(const struct swan_canvas *canvas, struct swan_rect r,
		      uint32_t argb);

/* A theme colour as 0xAARRGGBB, for swan_fill and swan_text. */
uint32_t swan_color(struct swan_ui *ui, enum swan_color color);

/* Themes. */

/* Switch to a built-in theme by name, from the next frame (swan redraws
 * straight away). Returns false, and changes nothing, if there's no such
 * theme. */
bool swan_set_theme(struct swan_ui *ui, const char *name);

/* The current theme's name, or "custom" for an app's own theme. */
const char *swan_theme_name(struct swan_ui *ui);

/* The built-in themes' names, from 0, then NULL: for a theme picker. */
const char *swan_theme_at(int index);

/* Switch to the next built-in theme, after the last one back to the first,
 * and from a custom theme to the first. Returns its name. For a button:
 *
 *     if (swan_button(ui, swan_theme_name(ui))) swan_next_theme(ui); */
const char *swan_next_theme(struct swan_ui *ui);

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

/* Everything below is how the macros above work. Apps don't need it. The
 * _with functions take the styles as an array and a count, for languages
 * that can't use C macros; swan_row_begin_with pairs with swan_row_end. */

enum swan__style_kind {
	SWAN__END,
	SWAN__W,
	SWAN__H,
	SWAN__W_FULL,
	SWAN__H_FULL,
	SWAN__P,
	SWAN__PX,
	SWAN__PY,
	SWAN__GAP,
	SWAN__GROW,
	SWAN__FLEX_1,
	SWAN__JUSTIFY,
	SWAN__ITEMS,
	SWAN__CENTER,
	SWAN__BG,
	SWAN__TEXT,
	SWAN__BG_RGB,
	SWAN__TEXT_RGB,
	SWAN__ROUNDED,
	SWAN__BOLD,
	SWAN__TEXT_SIZE,
	SWAN__SIZE,
	SWAN__VARIANT,
	SWAN__TEXT_ALIGN,
	SWAN__CACHE,
	SWAN__DOTTED,
	SWAN__FILLED,
	SWAN__DISABLED,
	SWAN__OVERFLOW_Y_AUTO,
	SWAN__AUTOFOCUS,
};

struct swan_style {
	enum swan__style_kind kind;
	float value;
	uint32_t rgb;
};

#define SWAN__STRINGIFY2(x) #x
#define SWAN__STRINGIFY(x) SWAN__STRINGIFY2(x)
#define SWAN__SITE __FILE__ ":" SWAN__STRINGIFY(__LINE__)
bool swan_input_at(const char *site, struct swan_ui *ui, char *text,
		   size_t capacity, const struct swan_style *styles, int count);
bool swan_input_with(struct swan_ui *ui, char *text, size_t capacity,
		     const struct swan_style *styles, int count);
void swan_row_begin_at(const char *site, struct swan_ui *ui,
		       const struct swan_style *styles, int count);
void swan_col_begin_at(const char *site, struct swan_ui *ui,
		       const struct swan_style *styles, int count);
bool swan_button_at(const char *site, struct swan_ui *ui, const char *text,
		    const struct swan_style *styles, int count);

/* Direct _with calls share one site per kind. Use key scopes for dynamic items. */
void swan_row_begin_with(struct swan_ui *ui, const struct swan_style *styles,
			 int count);
void swan_col_begin_with(struct swan_ui *ui, const struct swan_style *styles,
			 int count);
void swan_label_with(struct swan_ui *ui, const char *text,
		     const struct swan_style *styles, int count);
bool swan_button_with(struct swan_ui *ui, const char *text,
		      const struct swan_style *styles, int count);
void swan_progress_with(struct swan_ui *ui, float percent,
			const struct swan_style *styles, int count);
void swan_custom_with(struct swan_ui *ui, const struct swan_drawing *drawing,
		      const struct swan_style *styles, int count);
void swan_graph_with(struct swan_ui *ui, const float *values, int count,
		     const struct swan_style *styles, int style_count);
void swan_waveform_with(struct swan_ui *ui, const float *samples, int count,
			const struct swan_style *styles, int style_count);

#define SWAN__STYLE(k, v, c) \
	((struct swan_style){ .kind = (k), .value = (float)(v), .rgb = (c) })
/* The styles as an array and a count. The leading { .kind = SWAN__END } lets
 * the list be empty in strict C11; the extra comma from SWAN__CALL is fine
 * in an initializer. sizeof doesn't evaluate, so each style runs once. */
#define SWAN__LIST(...)                                                        \
	(const struct swan_style[]){ { .kind = SWAN__END }, __VA_ARGS__ } + 1, \
		(int)(sizeof((const struct swan_style[]){                      \
			      { .kind = SWAN__END }, __VA_ARGS__ }) /          \
		      sizeof(struct swan_style)) -                             \
			1
#define SWAN__INPUT(site, ui, text, cap, ...) \
	swan_input_at((site), (ui), (text), (cap), SWAN__LIST(__VA_ARGS__))
#define SWAN__CALL1(fn, ui, ...) fn((ui), SWAN__LIST(__VA_ARGS__))
#define SWAN__FIRST(first, ...) first
/* The once variable is named after the line, so nested blocks don't shadow
 * each other. */
#define SWAN__JOIN2(a, b) a##b
#define SWAN__JOIN(a, b) SWAN__JOIN2(a, b)
#define SWAN__ONCE SWAN__JOIN(swan__once_, __LINE__)
#define SWAN__CALL2(fn, ui, a, ...) fn((ui), (a), SWAN__LIST(__VA_ARGS__))
#define SWAN__CALL3(fn, ui, a, b, ...) \
	fn((ui), (a), (b), SWAN__LIST(__VA_ARGS__))

#endif
