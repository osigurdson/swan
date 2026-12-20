/* Internal: the frame. draw builds a tree of nodes; then swan lays it out and
 * paints it into a canvas. No Wayland here (swan.c owns the window), so tests
 * can render whole apps into memory. */
#ifndef SWAN_UI_H
#define SWAN_UI_H

#include "swan.h"
#include "canvas.h"
#include "layout.h"
#include "tiny-font.h"
#include <stddef.h>

enum { UI_NO_WIDGET = 0, UI_MAX_DEPTH = 64 };

struct node; /* what to paint for a node, alongside its layout_node */
struct paint; /* one step of painting: a node, or a custom drawing call */

/* A clickable area from the last frame, for hit testing. */
struct hit {
	int node;
	uint64_t id;
	float x, y, w, h;
	float advance, inset; /* advance > 0 for editable text */
};

/* Each retained pixel buffer has its own history. */
enum { MAX_DAMAGE = 32 };
struct frame_cache {
	struct snapshot *nodes;
	int count, capacity;
	unsigned scale;
	int width, height;
	struct swan_theme theme;
	struct rect damage[MAX_DAMAGE];
	int damage_count;
};

enum edit_op {
	EDIT_INSERT,
	EDIT_BACKSPACE,
	EDIT_DELETE,
	EDIT_LEFT,
	EDIT_RIGHT,
	EDIT_HOME,
	EDIT_END,
	EDIT_ALL,
	EDIT_POINT,
	EDIT_COPY,
	EDIT_CUT,
	EDIT_SUBMIT
};
struct edit_event {
	uint64_t target;
	enum edit_op op;
	bool shift;
	int column;
	uint32_t serial;
	char text[8];
	char *paste; /* owned by the queue until the next draw */
};
struct editor {
	uint64_t id;
	size_t cursor, anchor;
	int scroll;
};

struct swan_ui {
	const struct swan_app *app;
	const char *name;
	const struct swan_theme *theme;
	const struct swan_theme *next_theme; /* from swan_set_theme */
	struct tiny_font *font;
	unsigned scale120; /* 120 is 1x, 180 is 1.5x */
	int width, height; /* the window, in logical pixels */

	/* Input, set by the window. */
	bool pointer_inside;
	int pointer_x, pointer_y;
	uint64_t pressed; /* widget the left button went down on, or UI_NO_WIDGET */
	uint64_t released; /* widget clicked since the last frame, or UI_NO_WIDGET */

	/* Scroll positions survive rebuilding the node array by identity. */
	struct viewport *views, *old_views;
	uint64_t drag_view;
	float drag_inset;

	uint64_t focus;
	int autofocus; /* 0 waiting, positive node index, -1 after first paint */
	struct editor editor, previous_editor;
	struct edit_event *events;
	int event_count, event_capacity;
	bool submitted, caret_hidden, has_inputs;
	bool (*copy_selection)(void *, uint32_t, const char *, size_t);
	void *clipboard;

	/* The frame being built. Arrays grow as needed and are reused. */
	bool in_frame;
#ifdef SWAN_BACKDROP
	bool input_blocked;
#endif
	bool has_cache;
	bool acted; /* a widget reported an action this frame */
	struct canvas canvas;
	struct layout_node *layout;
	struct node *nodes;
	int count, capacity;
	struct paint *paint;
	int paint_count, paint_capacity;
	char *arena; /* text and component data copied from the app */
	size_t arena_used, arena_capacity;
	int stack[UI_MAX_DEPTH];
	uint64_t scope[UI_MAX_DEPTH];
	bool keyed[UI_MAX_DEPTH];
	int depth;
	struct occurrence *sites;
	int site_count, site_capacity;
	int draw_node; /* node that swan_fill and friends draw relative to */
	bool clip_open;
	bool debug_layout; /* SWAN_DEBUG=layout prints the tree each frame */
	struct hit *hits, *last_hits;
	int hit_count, last_hit_count, hit_capacity, last_hit_capacity;
};

bool swan__scroll(struct swan_ui *ui, float delta);
bool swan__scroll_press(struct swan_ui *ui);
bool swan__scroll_drag(struct swan_ui *ui);
void swan__reveal(struct swan_ui *ui, int node);

void ui_edit(struct swan_ui *ui, struct edit_event event);
void ui_point(struct swan_ui *ui, uint64_t id, int x, bool drag);
void ui_tab(struct swan_ui *ui, bool backwards);
bool ui_edit_buffer(struct swan_ui *ui, uint64_t id, char *text,
		    size_t capacity);

/* Pick the theme (SWAN_THEME, then the app's) and open the font. Prints why
 * and returns false if it can't. */
bool ui_init(struct swan_ui *ui, const struct swan_app *app);
void swan__fit(struct swan_ui *ui);
bool swan__shot(struct swan_ui *ui, const char *path);
void ui_free(struct swan_ui *ui);
void ui_set_scale(struct swan_ui *ui, unsigned scale120);

/* Run draw, lay out and paint into pixels (width x height buffer pixels). */
void ui_render(struct swan_ui *ui, uint32_t *pixels, int width, int height);

void ui_render_cached(struct swan_ui *ui, uint32_t *pixels, int width,
		      int height, struct frame_cache *cache);

/* The clickable widget at (x, y) in the last frame, or UI_NO_WIDGET. */
uint64_t ui_widget_at(const struct swan_ui *ui, int x, int y);

/* Built-in themes, NULL if name isn't one; and their names for messages. */
const struct swan_theme *theme_find(const char *name);
const struct swan_theme *theme_at(int index);
const char *theme_names(void);

#endif
