/* The frame: draw calls build a tree of nodes with their styles, then swan
 * lays it out (layout.c) and paints it (canvas.c). Painting after layout means
 * a container's size can depend on what comes after its begin call.
 *
 * Paint order is call order: a container's background, then its children,
 * then whatever comes next. Custom drawing (sw_fill, sw_text, clips) is
 * recorded relative to a node and painted in the same order. */
#define _GNU_SOURCE
#include "ui.h"
#include <errno.h>
#include "font-default.h"
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
	ROOT_PADDING = 8,
	DEFAULT_GAP = 8,
	TEXT_PX = 14, /* the default text size */
	TINY_WIDTH = 256, /* Tailwind's 3xs container */
	TINY_HEIGHT = 180,
	NO_TEXT = -1,
};

enum kind {
	K_ROOT,
	K_DIV,
	K_SPACER,
	K_LABEL,
	K_BUTTON,
	K_PROGRESS,
	K_SPACE,
	K_CUSTOM,
	K_INPUT,
	K_RANGE,
};

static const char *const kind_names[] = { "window", "div",    "spacer",
					  "label",  "button", "progress",
					  "space",  "custom", "input",
					  "range" };

enum size { SIZE_SM, SIZE_MD, SIZE_LG };
enum align { ALIGN_DEFAULT, ALIGN_LEFT, ALIGN_CENTER, ALIGN_RIGHT };
enum variant { VARIANT_SOLID, VARIANT_OUTLINE, VARIANT_GHOST };

/* Per size: control height, side padding, text size, minimum width, and the
 * height of a progress bar. */
static const struct {
	int height, padding, text_px, min_width, bar;
} sizes[] = {
	[SIZE_SM] = { 24, 8, 12, 40, 6 },
	[SIZE_MD] = { SW_ROW_HEIGHT, 12, 14, 64, 8 },
	[SIZE_LG] = { 40, 16, 16, 80, 12 },
};

struct viewport {
	struct viewport *next;
	uint64_t identity;
	int node;
	struct layout_scroll scroll;
	int current; /* node with sw_s.scroll_into_view(true), or 0 */
	uint64_t current_id, shown_id; /* shown_id: the last one scrolled to */
};

/* What a styled sw_space got in the last frame. */
struct space_size {
	uint64_t id;
	int w, h;
};

struct node {
	int viewport; /* nearest scrolling ancestor, or root (0) */
	bool overflow_y;
	sw_pointer *pointer; /* to fill in, from sw_s.pointer */
	bool told; /* pointer was given something */
	int told_w,
		told_h; /* the size sw_space returned, if styles may set it */
	bool sized;
	uint64_t identity;
	bool cached;
	uint32_t version;
	int owner;
	struct rect region;
	unsigned char kind, size, variant, text_px;
	unsigned char align; /* ALIGN_*, or ALIGN_DEFAULT for the kind's own */
	bool bold, has_bg, text_px_set, has_text, disabled;
	uint32_t bg, bg_content; /* bg_content: text colour on bg */
	uint32_t text; /* from sw_s.text */
	uint32_t content; /* the text colour here, and for children */
	uint32_t parent_content;
	uint32_t surface; /* the background colour here, painted or inherited */
	uint32_t parent_surface; /* the background colour behind this node */
	float radius; /* -1: the default for the kind */
	float value; /* progress */
	long text_at; /* arena offset, or NO_TEXT */
	long data_at;
	size_t bytes;
	void (*paint)(const sw_canvas *, const void *, size_t);
};

enum paint_type { P_NODE, P_FILL, P_TEXT, P_CLIP_BEGIN, P_CLIP_END };

struct paint {
	unsigned char type;
	int node;
	sw_rect r; /* relative to node */
	int radius;
	uint32_t argb;
	long text_at;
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

static void check_frame(sw_ui *ui, const char *call)
{
	if (!ui) {
		misuse(call,
		       "ui is NULL; pass the ui given to your draw function");
	}
	if (!ui->in_frame) {
		misuse(call,
		       "called outside draw; widget calls only work inside the draw function");
	}
}

/* Grow *array to hold at least need items of size bytes. */
static void reserve(void **array, int *capacity, int need, size_t size)
{
	if (need <= *capacity) {
		return;
	}
	int next = *capacity ? *capacity * 2 : 64;
	while (next < need) {
		next *= 2;
	}
	void *grown = realloc(*array, (size_t)next * size);
	if (!grown) {
		misuse("swan", "out of memory");
	}
	*array = grown;
	*capacity = next;
}

static void clear_events(sw_ui *ui)
{
	for (int i = 0; i < ui->event_count; i++)
		free(ui->events[i].paste);
	ui->event_count = 0;
}

void ui_edit(sw_ui *ui, struct edit_event event)
{
	if (!ui->focus) {
		free(event.paste);
		return;
	}
	reserve((void **)&ui->events, &ui->event_capacity, ui->event_count + 1,
		sizeof *ui->events);
	event.target = ui->focus;
	ui->events[ui->event_count++] = event;
	ui->caret_hidden = false;
}

static long arena_push(sw_ui *ui, const void *data, size_t size)
{
	const size_t align = _Alignof(max_align_t);
	size_t at = (ui->arena_used + align - 1) & ~(align - 1);
	if (at > SIZE_MAX / 2 || size > SIZE_MAX / 2 - at) {
		misuse("swan", "frame data too large");
	}

	if (at + size > ui->arena_capacity) {
		size_t next = ui->arena_capacity ? ui->arena_capacity * 2 :
						   4096;
		while (next < at + size) {
			next *= 2;
		}
		char *grown = realloc(ui->arena, next);
		if (!grown) {
			misuse("swan", "out of memory");
		}
		ui->arena = grown;
		ui->arena_capacity = next;
	}
	memcpy(ui->arena + at, data, size);
	ui->arena_used = at + size;
	return (long)at;
}

static void add_paint(sw_ui *ui, struct paint p)
{
	reserve((void **)&ui->paint, &ui->paint_capacity, ui->paint_count + 1,
		sizeof *ui->paint);
	ui->paint[ui->paint_count++] = p;
}

/* Colours. */

static uint32_t mix(uint32_t a, uint32_t b, unsigned t /* 0..256 */)
{
	uint32_t out = 0;

	for (int shift = 0; shift < 32; shift += 8) {
		unsigned ca = (a >> shift) & 0xff, cb = (b >> shift) & 0xff;
		out |= ((ca * (256 - t) + cb * t) >> 8) << shift;
	}
	return out;
}

static uint32_t with_alpha(uint32_t argb, unsigned alpha)
{
	return (argb & 0xffffff) | (uint32_t)alpha << 24;
}

/* The text colour for a background colour: its _CONTENT partner. */
static sw_color content_of(sw_color c)
{
	switch (c) {
	case SW_BASE_100:
	case SW_BASE_200:
	case SW_BASE_300:
	case SW_MUTED:
		return SW_BASE_CONTENT;
	case SW_BASE_CONTENT:
		return SW_BASE_100;
	default:
		/* Colours and their content colours come in pairs. */
		return c % 2 == 0 ? c + 1 : c - 1;
	}
}

static uint32_t theme_color(sw_ui *ui, float value, const char *call)
{
	int c = (int)value;
	if (value != (float)c || c < 0 || c >= SW_COLOR_COUNT) {
		misuse(call,
		       "%g isn't a theme colour; use sw_c.primary, sw_c.base_200 and so on",
		       (double)value);
	}
	return ui->theme->colors[c];
}

/* Text. Sizes are logical pixels; the font works in buffer pixels. */

static void use_text_size(sw_ui *ui, int px)
{
	tiny_font_set_size(ui->font, (unsigned)px * 64 * ui->scale120 / 120);
}

static float to_logical(const sw_ui *ui, int buffer_px)
{
	return (float)buffer_px * 120 / (float)ui->scale120;
}

static float text_width(sw_ui *ui, const char *text, int px, bool bold)
{
	use_text_size(ui, px);
	return to_logical(ui,
			  canvas_text_width(ui->font, text) + (bold ? 1 : 0));
}

static float text_height(sw_ui *ui, int px)
{
	struct tiny_font_metrics m = tiny_font_metrics_at(
		ui->font, (unsigned)px * 64 * ui->scale120 / 120);
	return to_logical(ui, m.ascender - m.descender);
}

/* Nodes. */

static int add_node(sw_ui *ui, enum kind kind, const char *call)
{
	if (ui->count == ui->capacity) {
		reserve((void **)&ui->layout, &ui->capacity, ui->count + 1,
			sizeof *ui->layout);
		/* Both arrays share one capacity; grow nodes to match. */
		struct node *nodes = realloc(
			ui->nodes, (size_t)ui->capacity * sizeof *ui->nodes);
		if (!nodes) {
			misuse(call, "out of memory");
		}
		ui->nodes = nodes;
	}

	int id = ui->count++;
	ui->layout[id] = layout_default();
	uint32_t inherited =
		id > 0 ? ui->nodes[ui->stack[ui->depth - 1]].content :
			 ui->theme->colors[SW_BASE_CONTENT];
	ui->nodes[id] = (struct node){
		.kind = (unsigned char)kind,
		.size = SIZE_MD,
		.text_px = TEXT_PX,
		.radius = -1,
		.text_at = NO_TEXT,
		.content = inherited,
		.parent_content = inherited,
		.surface = id > 0 ?
				   ui->nodes[ui->stack[ui->depth - 1]].surface :
				   ui->theme->colors[SW_BASE_100],
	};
	ui->nodes[id].parent_surface = ui->nodes[id].surface;
	if (id > 0) {
		int parent = ui->stack[ui->depth - 1];
		layout_append(ui->layout, parent, id);
		ui->nodes[id].viewport = ui->layout[parent].scroll ?
						 parent :
						 ui->nodes[parent].viewport;
	}
	add_paint(ui, (struct paint){ .type = P_NODE, .node = id });
	ui->draw_node = -1;
	return id;
}

static float style_number(sw_style s, const char *call, const char *what)
{
	if (!isfinite(s.value) || s.value < 0) {
		misuse(call, "%s is %g; pass a number, 0 or more", what,
		       (double)s.value);
	}
	return s.value;
}

static uint64_t next_identity(sw_ui *ui, uint64_t base, bool keyed);
static uint64_t identity(sw_ui *ui, const char *site, enum kind kind);
static void tell_pointer(sw_ui *ui, int id);
static uint64_t mix_id(uint64_t x);

/* Every item with the style takes a turn, whether its condition holds or not,
 * so items keep their identities as the current one moves. Labels have no
 * identity of their own. */
static void scroll_into_view(sw_ui *ui, int id, bool condition)
{
	uint64_t base = ui->scope[ui->depth - 1] ^ SW__SCROLL_INTO_VIEW;
	uint64_t item = next_identity(ui, mix_id(base), false);
	if (!condition)
		return;
	for (struct viewport *v = ui->views; v; v = v->next) {
		if (v->node == ui->nodes[id].viewport) {
			v->current = id;
			v->current_id = item;
		}
	}
}

/* One style, or each of a bundle's in turn. */
static void apply_style(sw_ui *ui, int id, sw_style s, const char *call)
{
	struct layout_node *l = &ui->layout[id];
	struct node *n = &ui->nodes[id];

	switch (s.kind) {
	case SW__BUNDLE:
		if (!s.list || s.list[0].kind != SW__BUNDLE_START) {
			misuse(call,
			       "an SW_STYLE is gone; it lasts until the end of the block it was written in, so don't return one from a function");
		}
		for (int i = 1; i <= s.count; i++) {
			apply_style(ui, id, s.list[i], call);
		}
		break;
	case SW__DIR:
	case SW__GRID:
		if (!l->container) {
			misuse(call,
			       "sw_s.flex_row, flex_col and grid_cols need a sw_div");
		}
		if (s.kind == SW__GRID && s.value < 1) {
			misuse(call,
			       "sw_s.grid_cols is %g; pass a whole number, 1 or more",
			       (double)s.value);
		}
		l->columns = s.kind == SW__GRID ? (int)s.value : 0;
		l->dir = s.kind == SW__DIR && s.value != 0 ? LAYOUT_ROW :
							     LAYOUT_COL;
		break;
	case SW__W:
		l->w_mode = LAYOUT_FIXED;
		l->w = style_number(s, call, "sw_s.w");
		break;
	case SW__H:
		l->h_mode = LAYOUT_FIXED;
		l->h = style_number(s, call, "sw_s.h");
		break;
	case SW__W_FULL:
		l->w_mode = LAYOUT_FULL;
		break;
	case SW__H_FULL:
		l->h_mode = LAYOUT_FULL;
		break;
	case SW__P:
		for (int side = 0; side < 4; side++) {
			l->pad[side] = style_number(s, call, "sw_s.p");
		}
		break;
	case SW__PX:
		l->pad[LAYOUT_LEFT] = l->pad[LAYOUT_RIGHT] =
			style_number(s, call, "sw_s.px");
		break;
	case SW__PY:
		l->pad[LAYOUT_TOP] = l->pad[LAYOUT_BOTTOM] =
			style_number(s, call, "sw_s.py");
		break;
	case SW__OVERFLOW_Y_AUTO:
		if (!l->container)
			misuse(call, "sw_s.overflow_y_auto needs a sw_div");
		n->overflow_y = true;
		break;
	case SW__POINTER:
		if (!s.pointer)
			misuse(call,
			       "sw_s.pointer is NULL; pass the address of a sw_pointer");
		if (n->kind == K_INPUT)
			misuse(call, "an input keeps the mouse for its text");
		n->pointer = s.pointer;
		*s.pointer = (sw_pointer){ 0 };
		break;
	case SW__SCROLL_INTO_VIEW:
		scroll_into_view(ui, id, s.value != 0);
		break;
	case SW__CACHE:
		if (!l->container) {
			misuse(call, "sw_s.cache needs a sw_div");
		}
		ui->has_cache = n->cached = true;
		n->version = s.version;
		break;
	case SW__GAP:
		l->gap = style_number(s, call, "sw_s.gap");
		break;
	case SW__GROW:
		l->grow = style_number(s, call, "sw_s.grow");
		l->basis_zero = false;
		break;
	case SW__FLEX_1:
		l->grow = 1;
		l->basis_zero = true;
		break;
	case SW__JUSTIFY:
		l->justify = (unsigned char)s.value;
		break;
	case SW__ITEMS:
		l->items = (unsigned char)s.value;
		break;
	case SW__INTENT:
		if (n->kind != K_BUTTON) {
			misuse(call,
			       "sw_s.primary, sw_s.error and so on are for buttons; here, use the same name in sw_s.bg or sw_s.text");
		}
		/* fall through */
	case SW__BG:
		n->has_bg = true;
		n->bg = theme_color(ui, s.value, call);
		n->bg_content =
			ui->theme->colors[content_of((sw_color)(int)s.value)];
		break;
	case SW__TEXT:
		n->has_text = true;
		n->text = theme_color(ui, s.value, call);
		break;
	case SW__ROUNDED:
		n->radius = style_number(s, call, "sw_s.rounded");
		break;
	case SW__AUTOFOCUS:
		if (n->kind != K_INPUT)
			misuse(call, "sw_s.autofocus needs a sw_input");
		if (ui->autofocus == 0)
			ui->autofocus = id;
		break;
	case SW__TRUNCATE:
		if (n->kind != K_LABEL)
			misuse(call,
			       "sw_s.truncate is for labels; put it on the sw_label with the long text");
		l->shrinks = true;
		break;
	case SW__DISABLED:
		n->disabled = (n->kind == K_BUTTON || n->kind == K_RANGE) &&
			      s.value != 0;
		break;
	case SW__BOLD:
		n->bold = true;
		break;
	case SW__TEXT_SIZE:
		if (!(s.value >= 1 && s.value <= 255)) {
			misuse(call, "text size is %g; pass 1 to 255 px",
			       (double)s.value);
		}
		n->text_px = (unsigned char)s.value;
		n->text_px_set = true;
		break;
	case SW__SIZE:
		n->size = (unsigned char)s.value;
		break;
	case SW__DOTTED:
	case SW__FILLED:
		break; /* handled by graph and waveform components */
	case SW__VARIANT:
		n->variant = (unsigned char)s.value;
		break;
	case SW__TEXT_ALIGN:
		n->align = (unsigned char)s.value;
		break;
	default:
		misuse(call, "unknown style %d; use the styles in sw_s",
		       (int)s.kind);
	}
}

static void apply_styles(sw_ui *ui, int id, const sw_style *styles, int count,
			 const char *call)
{
	const struct layout_node *l = &ui->layout[id];
	struct node *n = &ui->nodes[id];

	if (count < 0 || (count > 0 && !styles)) {
		misuse(call, "styles are missing; pass styles from sw_s");
	}
	for (int i = 0; i < count; i++) {
		apply_style(ui, id, styles[i], call);
	}
	if (n->overflow_y && l->dir == LAYOUT_ROW) {
		misuse(call,
		       "sw_s.overflow_y_auto scrolls children that stack, so it can't go with sw_s.flex_row");
	}
	if (n->has_bg) {
		n->surface = n->bg;
	}
	n->content = n->has_text ? n->text :
		     n->has_bg	 ? n->bg_content :
				   n->parent_content;
	/* The kinds with a call site of their own do this themselves. */
	if (n->pointer && n->kind != K_DIV && n->kind != K_BUTTON &&
	    n->kind != K_SPACE && n->kind != K_RANGE) {
		n->identity = identity(ui, "pointer", n->kind);
		tell_pointer(ui, id);
	}
}

/* Containers. */

/* Count occurrences per parent and call site, so unrelated siblings never
 * change a button's identity. The table is cleared and reused each frame. */
struct occurrence {
	uint64_t base;
	unsigned count;
};

/* SplitMix64 finalizer. Zero is reserved for UI_NO_WIDGET. */
static uint64_t mix_id(uint64_t x)
{
	x = (x ^ (x >> 30)) * UINT64_C(0xbf58476d1ce4e5b9);
	x = (x ^ (x >> 27)) * UINT64_C(0x94d049bb133111eb);
	x ^= x >> 31;
	return x ? x : 1;
}

static struct occurrence *slot(sw_ui *ui, uint64_t base)
{
	unsigned mask = (unsigned)ui->site_capacity - 1;
	unsigned i = (unsigned)base & mask;
	while (ui->sites[i].base && ui->sites[i].base != base)
		i = (i + 1) & mask;
	return &ui->sites[i];
}

static uint64_t next_identity(sw_ui *ui, uint64_t base, bool keyed)
{
	if (ui->site_count >= ui->site_capacity / 2) {
		int old_cap = ui->site_capacity;
		struct occurrence *old = ui->sites;
		ui->sites = NULL;
		reserve((void **)&ui->sites, &ui->site_capacity, old_cap + 1,
			sizeof *old);
		memset(ui->sites, 0, (size_t)ui->site_capacity * sizeof *old);
		for (int i = 0; i < old_cap; i++)
			if (old[i].base)
				*slot(ui, old[i].base) = old[i];
		free(old);
	}
	struct occurrence *entry = slot(ui, base);
	if (!entry->base) {
		entry->base = base;
		ui->site_count++;
	} else if (keyed) {
		misuse("sw_key", "duplicate key under the same parent");
	}
	return mix_id(base + entry->count++);
}

static uint64_t identity(sw_ui *ui, const char *site, enum kind kind)
{
	uint64_t hash = ui->scope[ui->depth - 1] ^ (uint64_t)kind;
	for (; *site; site++)
		hash = (hash ^ (unsigned char)*site) * UINT64_C(1099511628211);
	return next_identity(ui, mix_id(hash), false);
}

void sw_key_begin(sw_ui *ui, uint64_t key)
{
	check_frame(ui, "sw_key");
	if (ui->depth == UI_MAX_DEPTH)
		misuse("sw_key", "too many nested scopes");
	/* Keep appending children to the same layout parent. */
	ui->stack[ui->depth] = ui->stack[ui->depth - 1];
	ui->scope[ui->depth] = next_identity(
		ui, mix_id(mix_id(ui->scope[ui->depth - 1]) ^ key), true);
	ui->keyed[ui->depth++] = true;
}

void sw_key_end(sw_ui *ui)
{
	check_frame(ui, "sw_key_end");
	if (ui->depth <= 1 || !ui->keyed[ui->depth - 1])
		misuse("sw_key_end", "expected an open key scope");
	ui->depth--;
}

/* Reuse only positions present in the previous frame. New views start at
 * zero. Prepending puts nested views first when routing pointer events. */
static void begin_view(sw_ui *ui, int id, uint64_t key)
{
	struct viewport **link = &ui->old_views;
	while (*link && (*link)->identity != key)
		link = &(*link)->next;
	struct viewport *view = *link;
	if (view) {
		*link = view->next;
	} else {
		view = calloc(1, sizeof *view);
		if (!view)
			misuse("sw_div", "out of memory");
		view->identity = key;
	}
	view->node = id;
	view->current = 0;
	view->current_id = 0;
	view->next = ui->views;
	ui->views = view;
	ui->layout[id].scroll = &view->scroll;
}

/* Views are listed last first. Put the old ones back in the order draw made
 * them, so begin_view finds each at the front instead of the far end. */
static struct viewport *reverse_views(struct viewport *view)
{
	struct viewport *reversed = NULL;

	while (view) {
		struct viewport *next = view->next;
		view->next = reversed;
		reversed = view;
		view = next;
	}
	return reversed;
}

static void free_views(struct viewport *view)
{
	while (view) {
		struct viewport *next = view->next;
		free(view);
		view = next;
	}
}

void sw_div_begin_at(const char *site, sw_ui *ui, const sw_style *styles,
		     int count)
{
	check_frame(ui, "sw_div");
	if (ui->depth == UI_MAX_DEPTH) {
		misuse("sw_div", "more than %d divs inside each other",
		       UI_MAX_DEPTH);
	}
	int id = add_node(ui, K_DIV, "sw_div");
	struct layout_node *l = &ui->layout[id];
	l->container = true;
	l->gap = DEFAULT_GAP;
	l->items = LAYOUT_STRETCH; /* like Tailwind: items-stretch */
	apply_styles(ui, id, styles, count, "sw_div");
	ui->scope[ui->depth] = identity(ui, site, K_DIV);
	ui->nodes[id].identity = ui->scope[ui->depth];
	tell_pointer(ui, id);
	if (ui->nodes[id].overflow_y)
		begin_view(ui, id, ui->scope[ui->depth]);
	ui->keyed[ui->depth] = false;
	ui->stack[ui->depth++] = id;
}

void sw_div_begin_with(sw_ui *ui, const sw_style *styles, int count)
{
	sw_div_begin_at("", ui, styles, count);
}

void sw_div_end(sw_ui *ui)
{
	check_frame(ui, "sw_div_end");
	if (ui->depth <= 1) {
		misuse("sw_div_end",
		       "no div is open; call it only inside sw_div(ui) { }");
	}
	if (ui->keyed[ui->depth - 1])
		misuse("sw_div_end", "close sw_key first");
	ui->depth--;
	ui->draw_node = -1;
}

void sw_spacer(sw_ui *ui)
{
	check_frame(ui, "sw_spacer");
	int id = add_node(ui, K_SPACER, "sw_spacer");
	ui->layout[id].grow = 1;
}

/* Widgets. */

static long copy_text(sw_ui *ui, const char *text, const char *call)
{
	if (!text) {
		misuse(call, "text is NULL; pass a string, such as \"\"");
	}
	return arena_push(ui, text, strlen(text) + 1);
}

static const char *text_at(const sw_ui *ui, long at)
{
	return ui->arena + at;
}

/* A widget's natural size, unless a style set its own. */
static void set_natural(sw_ui *ui, int id, float w, float h)
{
	ui->layout[id].natural_w = ui->layout[id].min_w = w;
	ui->layout[id].natural_h = ui->layout[id].min_h = h;
}

/* For widgets with a size of their own (bars, graphs, custom spaces): the
 * natural size is fixed, so items-stretch leaves them alone, as CSS does
 * for <progress> and <img>. W_FULL, H_FULL and GROW still apply. */
static void set_natural_fixed(sw_ui *ui, int id, float w, float h)
{
	struct layout_node *l = &ui->layout[id];

	set_natural(ui, id, w, h);
	if (l->w_mode == LAYOUT_AUTO) {
		l->w_mode = LAYOUT_FIXED;
		l->w = w;
	}
	if (l->h_mode == LAYOUT_AUTO) {
		l->h_mode = LAYOUT_FIXED;
		l->h = h;
	}
}

void sw_label_with(sw_ui *ui, const char *text, const sw_style *styles,
		   int count)
{
	check_frame(ui, "sw_label");
	long at = copy_text(ui, text, "sw_label");
	int id = add_node(ui, K_LABEL, "sw_label");
	apply_styles(ui, id, styles, count, "sw_label");

	struct node *n = &ui->nodes[id];
	struct layout_node *l = &ui->layout[id];
	n->text_at = at;
	set_natural(ui, id,
		    text_width(ui, text, n->text_px, n->bold) +
			    l->pad[LAYOUT_LEFT] + l->pad[LAYOUT_RIGHT],
		    text_height(ui, n->text_px) + l->pad[LAYOUT_TOP] +
			    l->pad[LAYOUT_BOTTOM]);
	if (l->shrinks)
		l->min_w = l->pad[LAYOUT_LEFT] + l->pad[LAYOUT_RIGHT];
}

bool sw_btn_with(sw_ui *ui, const char *text, const sw_style *styles, int count)
{
	return sw_btn_at("", ui, text, styles, count);
}

bool sw_btn_at(const char *site, sw_ui *ui, const char *text,
	       const sw_style *styles, int count)
{
	check_frame(ui, "sw_btn");
	long at = copy_text(ui, text, "sw_btn");
	int id = add_node(ui, K_BUTTON, "sw_btn");
	apply_styles(ui, id, styles, count, "sw_btn");

	struct node *n = &ui->nodes[id];
	if (n->size > SIZE_LG) {
		n->size = SIZE_MD;
	}
	if (!n->text_px_set) {
		n->text_px = (unsigned char)sizes[n->size].text_px;
	}
	n->text_at = at;
	float width = text_width(ui, text, n->text_px, n->bold) +
		      2.0f * (float)sizes[n->size].padding;
	if (width < (float)sizes[n->size].min_width) {
		width = (float)sizes[n->size].min_width;
	}
	set_natural(ui, id, width, (float)sizes[n->size].height);

	n->identity = identity(ui, site, K_BUTTON);
	if (!n->disabled)
		tell_pointer(ui, id);
	if (!n->disabled && ui->released == n->identity) {
		ui->released = UI_NO_WIDGET;
		ui->acted = true;
		return true;
	}
	return false;
}

bool sw_input_at(const char *site, sw_ui *ui, char *text, size_t capacity,
		 const sw_style *styles, int count)
{
	check_frame(ui, "sw_input");
	if (!text || !capacity || !memchr(text, 0, capacity))
		misuse("sw_input",
		       "pass a terminated string and its capacity in bytes");
	int id = add_node(ui, K_INPUT, "sw_input");
	apply_styles(ui, id, styles, count, "sw_input");
	struct node *n = &ui->nodes[id];
	if (n->size > SIZE_LG)
		n->size = SIZE_MD;
	if (!n->text_px_set)
		n->text_px = (unsigned char)sizes[n->size].text_px;
	set_natural(ui, id, 180, (float)sizes[n->size].height);
	ui->layout[id].min_w = 0; /* long text scrolls inside it */
	n->identity = identity(ui, site, K_INPUT);
	ui->has_inputs = true;
	bool changed = ui_edit_buffer(ui, n->identity, text, capacity);
	n->text_at = copy_text(ui, text, "sw_input");
	return changed;
}

bool sw_input_with(sw_ui *ui, char *text, size_t capacity,
		   const sw_style *styles, int count)
{
	return sw_input_at("", ui, text, capacity, styles, count);
}

bool sw_input_submitted(sw_ui *ui)
{
	check_frame(ui, "sw_input_submitted");
	return ui->submitted;
}

void sw_progress_with(sw_ui *ui, float percent, const sw_style *styles,
		      int count)
{
	check_frame(ui, "sw_progress");
	int id = add_node(ui, K_PROGRESS, "sw_progress");
	apply_styles(ui, id, styles, count, "sw_progress");

	struct node *n = &ui->nodes[id];
	if (n->size > SIZE_LG) {
		n->size = SIZE_MD;
	}
	n->value = isfinite(percent) ? percent : 0;
	n->value = n->value < 0 ? 0 : n->value > 100 ? 100 : n->value;
	set_natural_fixed(ui, id, 120, (float)sizes[n->size].bar);
	ui->layout[id].min_w = ui->layout[id].min_h = 0;
}

static int iround(float v)
{
	return v >= 0 ? (int)(v + 0.5f) : -(int)(-v + 0.5f);
}

static bool side_down(const sw_ui *ui, int button, uint64_t id)
{
	return ui->side_pressed[button] == id || ui->side_let_go[button] == id;
}

/* Fill in what sw_s.pointer asked for. This frame isn't laid out yet, so
 * positions come from the last one. */
static void tell_pointer(sw_ui *ui, int id)
{
	struct node *n = &ui->nodes[id];
	const struct hit *hit = NULL;

	if (!n->pointer)
		return;
	ui->wants_mods = true;
#ifdef SWAN_BACKDROP
	if (ui->input_blocked)
		return;
#endif
	for (int i = 0; !hit && i < ui->last_hit_count; i++) {
		if (ui->last_hits[i].id == n->identity)
			hit = &ui->last_hits[i];
	}
	if (!hit)
		return; /* new this frame */
	sw_pointer p = {
		.over = hit->over,
		.down = ui->pressed == hit->id || ui->let_go == hit->id,
		.right_down = side_down(ui, UI_RIGHT, hit->id),
		.middle_down = side_down(ui, UI_MIDDLE, hit->id),
		.clicked = ui->released == hit->id,
		.right_clicked = ui->side_clicked[UI_RIGHT] == hit->id,
		.middle_clicked = ui->side_clicked[UI_MIDDLE] == hit->id,
		.x = ui->exact_x - hit->x,
		.y = ui->exact_y - hit->y,
		.w = hit->w,
		.h = hit->h,
	};
	p.double_clicked = p.clicked && ui->double_clicked;
	if (p.down || p.right_down || p.middle_down) {
		p.dragged = ui->dragged;
		p.dx = ui->drag_x;
		p.dy = ui->drag_y;
	}
	if (ui->wheel_on == hit->id) {
		p.wheel_x = ui->wheel_x;
		p.wheel_y = ui->wheel_y;
	}
	bool acted = p.clicked || p.right_clicked || p.middle_clicked ||
		     p.wheel_x != 0 || p.wheel_y != 0;
	n->told = p.over || p.down || p.right_down || p.middle_down || acted;
	if (n->told) {
		unsigned mods = acted && ui->clicked_mods ? ui->click_mods :
							    ui->mods;
		p.shift = mods & UI_SHIFT;
		p.ctrl = mods & UI_CTRL;
		p.alt = mods & UI_ALT;
	}
	*n->pointer = p;
	/* What the app does about it may show in what this frame has already
	 * drawn, so draw once more. The next frame has nothing new to tell. */
	if (ui->stirred && (n->told || hit->told))
		ui->acted = true;
}

static int clamp_percent(int value)
{
	return value < 0 ? 0 : value > 100 ? 100 : value;
}

/* The thumb is a circle as tall as the range, so its centre stops half of
 * that short of each end. */
bool sw_range_at(const char *site, sw_ui *ui, int *value,
		 const sw_style *styles, int count)
{
	check_frame(ui, "sw_range");
	if (!value)
		misuse("sw_range",
		       "value is NULL; pass the address of an int, such as &volume");
	int id = add_node(ui, K_RANGE, "sw_range");
	apply_styles(ui, id, styles, count, "sw_range");
	struct node *n = &ui->nodes[id];
	n->identity = identity(ui, site, K_RANGE);
	if (n->size > SIZE_LG)
		n->size = SIZE_MD;
	set_natural_fixed(ui, id, 120, (float)(16 + 4 * n->size));

	bool changed = false;
	if (!n->disabled) {
		sw_pointer own, *asked = n->pointer;
		n->pointer = &own;
		tell_pointer(ui, id);
		if (asked)
			*asked = own;
		n->pointer = NULL;
		sw_pointer p = own;
		float travel = p.w - p.h;
		if (p.down && travel > 0) {
			float at = p.x - p.h / 2;
			if (ui->grabbed != n->identity) {
				/* Caught by the thumb, it mustn't jump. */
				float off =
					at -
					travel * (float)clamp_percent(*value) /
						100;
				ui->grabbed = n->identity;
				ui->grab = fabsf(off) <= p.h / 2 ? off : 0;
			}
			int to = iround(fminf(
				100, fmaxf(0, (at - ui->grab) * 100 / travel)));
			changed = to != *value;
			*value = to;
		}
		if (ui->grabbed == n->identity && ui->pressed != n->identity)
			ui->grabbed = UI_NO_WIDGET;
	}
	n->value = (float)clamp_percent(*value);
	return changed;
}

void sw_custom_with(sw_ui *ui, const sw_drawing *drawing,
		    const sw_style *styles, int count)
{
	check_frame(ui, "sw_custom");
	if (!drawing || !drawing->paint || drawing->width < 0 ||
	    drawing->height < 0 || (drawing->bytes && !drawing->data)) {
		misuse("sw_custom",
		       "pass a paint callback, nonnegative sizes and data for nonzero bytes");
	}
	int id = add_node(ui, K_CUSTOM, "sw_custom");
	apply_styles(ui, id, styles, count, "sw_custom");
	struct node *n = &ui->nodes[id];
	n->paint = drawing->paint;
	n->bytes = drawing->bytes;
	if (n->bytes) {
		n->data_at = arena_push(ui, drawing->data, n->bytes);
	}
	set_natural_fixed(ui, id, (float)drawing->width,
			  (float)drawing->height);
	/* paint is given the size it gets, so it never spills. */
	ui->layout[id].min_w = ui->layout[id].min_h = 0;
}

/* Building blocks. */

sw_rect sw_space_at(const char *site, sw_ui *ui, int w, int h,
		    const sw_style *styles, int count)
{
	check_frame(ui, "sw_space");
	if (w < 0 || h < 0) {
		misuse("sw_space", "size %d x %d is negative; pass 0 or more",
		       w, h);
	}
	int id = add_node(ui, K_SPACE, "sw_space");
	apply_styles(ui, id, styles, count, "sw_space");
	ui->nodes[id].identity = identity(ui, site, K_SPACE);
	tell_pointer(ui, id);
	const struct layout_node *l = &ui->layout[id];
	bool sized = l->w_mode != LAYOUT_AUTO || l->h_mode != LAYOUT_AUTO ||
		     l->grow > 0;
	set_natural_fixed(ui, id, (float)w, (float)h);
	ui->draw_node = id;
	if (!sized)
		return (sw_rect){ 0, 0, w, h };
	/* The app draws at the size it gets, so it may be less than w and h. */
	ui->layout[id].min_w = ui->layout[id].min_h = 0;

	/* Until it has been laid out, the best guess. */
	struct node *n = &ui->nodes[id];
	n->sized = true;
	n->told_w = l->w_mode == LAYOUT_FIXED ? iround(l->w) : w;
	n->told_h = l->h_mode == LAYOUT_FIXED ? iround(l->h) : h;
	/* They come in the same order each frame, so this is quick. */
	for (int i = 0; i < ui->size_count; i++) {
		int at = (ui->next_size + i) % ui->size_count;
		if (ui->sizes[at].id == n->identity) {
			n->told_w = ui->sizes[at].w;
			n->told_h = ui->sizes[at].h;
			ui->next_size = at + 1;
			break;
		}
	}
	return (sw_rect){ 0, 0, n->told_w, n->told_h };
}

uint32_t sw_argb(sw_ui *ui, sw_color color)
{
	check_frame(ui, "sw_argb");
	return theme_color(ui, (float)color, "sw_argb");
}

/* Themes. A switch waits for the next frame, so one frame never mixes two
 * themes' colours. */

bool sw_set_theme(sw_ui *ui, const char *name)
{
	check_frame(ui, "sw_set_theme");
	const sw_theme *theme = name ? theme_find(name) : NULL;
	if (!theme) {
		return false;
	}
	if (theme != ui->theme) {
		ui->next_theme = theme;
		ui->acted = true; /* draw again, in the new theme */
	}
	return true;
}

const char *sw_theme_name(sw_ui *ui)
{
	check_frame(ui, "sw_theme_name");
	const sw_theme *theme = ui->next_theme ? ui->next_theme : ui->theme;
	return theme->name ? theme->name : "custom";
}

const char *sw_theme_at(int index)
{
	const sw_theme *theme = theme_at(index);
	return theme ? theme->name : NULL;
}

/* Switch step themes along the list, wrapping at both ends. */
static const char *theme_step(sw_ui *ui, int step)
{
	const char *current = sw_theme_name(ui);
	int at = -1, count = 0; /* a custom theme isn't in the list */
	for (; theme_at(count); count++) {
		if (strcmp(theme_at(count)->name, current) == 0) {
			at = count;
		}
	}
	int to = at < 0 && step < 0 ? count - 1 : (at + step + count) % count;
	sw_set_theme(ui, theme_at(to)->name);
	return theme_at(to)->name;
}

const char *sw_next_theme(sw_ui *ui)
{
	check_frame(ui, "sw_next_theme");
	return theme_step(ui, 1);
}

const char *sw_prev_theme(sw_ui *ui)
{
	check_frame(ui, "sw_prev_theme");
	return theme_step(ui, -1);
}

#ifdef SWAN_BACKDROP
void sw_backdrop(sw_ui *ui, void (*draw)(sw_ui *, void *), void *state)
{
	check_frame(ui, "sw_backdrop");
	ui->input_blocked = true;
	ui->pressed = ui->released = ui->focus = UI_NO_WIDGET;
	ui->drag_view = 0;
	ui->autofocus = -1;
	clear_events(ui);
	draw(ui, state);
	ui->draw_node = -1;
}
#endif

static int draw_node(const sw_ui *ui)
{
	return ui->draw_node >= 0 ? ui->draw_node : ui->stack[ui->depth - 1];
}

void sw_fill(sw_ui *ui, sw_rect r, int radius, sw_color color)
{
	check_frame(ui, "sw_fill");
	sw_fill_argb(ui, r, radius, theme_color(ui, (float)color, "sw_fill"));
}

void sw_fill_argb(sw_ui *ui, sw_rect r, int radius, uint32_t argb)
{
	check_frame(ui, "sw_fill");
	if (radius < 0) {
		misuse("sw_fill", "radius is %d; pass 0 for square corners",
		       radius);
	}
	add_paint(ui, (struct paint){ .type = P_FILL,
				      .node = draw_node(ui),
				      .r = r,
				      .radius = radius,
				      .argb = argb });
}

void sw_clip_begin(sw_ui *ui, sw_rect r, int radius)
{
	check_frame(ui, "sw_clip_begin");
	if (ui->clip_open) {
		misuse("sw_clip_begin",
		       "clips don't nest; call sw_clip_end first");
	}
	if (radius < 0) {
		misuse("sw_clip_begin",
		       "radius is %d; pass 0 for square corners", radius);
	}
	ui->clip_open = true;
	add_paint(ui, (struct paint){ .type = P_CLIP_BEGIN,
				      .node = draw_node(ui),
				      .r = r,
				      .radius = radius });
}

void sw_clip_end(sw_ui *ui)
{
	check_frame(ui, "sw_clip_end");
	if (!ui->clip_open) {
		misuse("sw_clip_end",
		       "no clip is active; call sw_clip_begin first");
	}
	ui->clip_open = false;
	add_paint(ui, (struct paint){ .type = P_CLIP_END });
}

void sw_text(sw_ui *ui, int x, int y, const char *text, sw_color color)
{
	check_frame(ui, "sw_text");
	sw_text_argb(ui, x, y, text, theme_color(ui, (float)color, "sw_text"));
}

void sw_text_argb(sw_ui *ui, int x, int y, const char *text, uint32_t argb)
{
	check_frame(ui, "sw_text");
	long at = copy_text(ui, text, "sw_text");
	add_paint(ui, (struct paint){ .type = P_TEXT,
				      .node = draw_node(ui),
				      .r = { x, y, 0, 0 },
				      .argb = argb,
				      .text_at = at });
}

sw_rect sw_window_rect(sw_ui *ui)
{
	check_frame(ui, "sw_window_rect");
	return (sw_rect){ 0, 0, ui->width, ui->height };
}

bool sw_xs(sw_ui *ui)
{
	check_frame(ui, "sw_xs");
	return ui->width >= 480;
}

bool sw_sm(sw_ui *ui)
{
	check_frame(ui, "sw_sm");
	return ui->width >= 640;
}

bool sw_md(sw_ui *ui)
{
	check_frame(ui, "sw_md");
	return ui->width >= 768;
}

bool sw_lg(sw_ui *ui)
{
	check_frame(ui, "sw_lg");
	return ui->width >= 1024;
}

/* A side that was sized to fit the content doesn't count, or a small popup
 * would switch itself to its tiny version. Width is 0 while measuring. */
static bool too_small(int size, int fitted, int least)
{
	return size && size < least && size != fitted;
}

bool sw_tiny(sw_ui *ui)
{
	check_frame(ui, "sw_tiny");
	return too_small(ui->width, ui->fitted_width, TINY_WIDTH) ||
	       too_small(ui->height, ui->fitted_height, TINY_HEIGHT);
}

int sw_text_width(sw_ui *ui, const char *text)
{
	check_frame(ui, "sw_text_width");
	if (!text) {
		misuse("sw_text_width",
		       "text is NULL; pass a string, such as \"\"");
	}
	return (int)ceilf(text_width(ui, text, TEXT_PX, false));
}

int sw_text_height(sw_ui *ui)
{
	check_frame(ui, "sw_text_height");
	return (int)ceilf(text_height(ui, TEXT_PX));
}

/* Painting. */

/* Logical to buffer pixels, rounding each edge, so boxes that touch in
 * logical pixels still touch at any scale. */
static struct rect to_buffer(const sw_ui *ui, float x, float y, float w,
			     float h)
{
	float s = (float)ui->scale120 / 120;
	int x0 = iround(x * s), y0 = iround(y * s);
	int x1 = iround((x + w) * s), y1 = iround((y + h) * s);
	return (struct rect){ x0, y0, x1 - x0, y1 - y0 };
}

static struct rect node_rect(const sw_ui *ui, int id)
{
	const struct layout_node *l = &ui->layout[id];
	return to_buffer(ui, l->x, l->y, l->width, l->height);
}

static float scaled(const sw_ui *ui, float logical)
{
	return logical * (float)ui->scale120 / 120;
}

/* Text from x: at the top of r, as in CSS, or centred in it (buttons). */
static void paint_text(sw_ui *ui, int x, struct rect r, const char *text,
		       int px, bool bold, uint32_t argb, bool centre)
{
	use_text_size(ui, px);
	struct tiny_font_metrics m = tiny_font_metrics(ui->font);
	int top = centre ? (r.h - (m.ascender - m.descender)) / 2 : 0;
	int baseline = r.y + top + m.ascender;
	canvas_text(&ui->canvas, ui->font, x, baseline, text, argb);
	if (bold) {
		canvas_text(&ui->canvas, ui->font, x + 1, baseline, text, argb);
	}
}

/* As many characters as fit in r and an ellipsis. False if the text fits. */
static bool paint_truncated(sw_ui *ui, const struct node *n, struct rect r)
{
	char *text = ui->arena + n->text_at;
	const char *end = text;

	use_text_size(ui, n->text_px);
	/* Rounding to buffer pixels can make the box one short. */
	int room = r.w + 1 - (n->bold ? 1 : 0);
	int advance = tiny_font_metrics(ui->font).advance;
	if (canvas_text_width(ui->font, text) <= room) {
		return false;
	}
	int count = room / advance;
	if (count < 1) {
		return true; /* no room even for the ellipsis */
	}
	for (int i = 1; i < count; i++) {
		utf8_next(&end);
	}
	char *cut = text + (end - text);
	char saved = *cut;
	*cut = 0;
	paint_text(ui, r.x, r, text, n->text_px, n->bold, n->content, false);
	*cut = saved;
	paint_text(ui, r.x + (count - 1) * advance, r, "\u2026", n->text_px,
		   n->bold, n->content, false);
	return true;
}

static float view_width(const struct layout_node *l)
{
	return l->scroll->max > 0 ? fmaxf(0, l->width - SCROLL_GUTTER) :
				    l->width;
}

/* The same viewport edges constrain pointer hits and painting. */
static bool in_views(const sw_ui *ui, int id, float x, float y)
{
	for (int v = ui->nodes[id].viewport; v; v = ui->nodes[v].viewport) {
		const struct layout_node *l = &ui->layout[v];
		if (x < l->x || x >= l->x + view_width(l) || y < l->y ||
		    y >= l->y + l->height)
			return false;
	}
	return true;
}

static bool move_view(struct layout_scroll *scroll, float delta)
{
	float old = scroll->offset;
	scroll->offset = fminf(scroll->max, fmaxf(0, old + delta));
	return old != scroll->offset;
}

static bool points_at(const sw_ui *ui, int id)
{
	const struct layout_node *l = &ui->layout[id];
	float x = ui->pointer_x, y = ui->pointer_y;
#ifdef SWAN_BACKDROP
	if (ui->input_blocked)
		return false;
#endif
	return ui->pointer_inside && x >= l->x && x < l->x + l->width &&
	       y >= l->y && y < l->y + l->height && in_views(ui, id, x, y);
}

bool sw__scroll(sw_ui *ui, float delta)
{
	for (struct viewport *v = ui->views; v; v = v->next) {
		if (points_at(ui, v->node) && move_view(&v->scroll, delta)) {
			ui->pressed = UI_NO_WIDGET;
			return true;
		}
	}
	return false;
}

/* Tab may focus an input outside a viewport. Reveal it from the inside
 * out, accounting for each inner movement before checking its parent. */
void sw__reveal(sw_ui *ui, int id)
{
	float y = ui->layout[id].y, h = ui->layout[id].height;
	for (int v = ui->nodes[id].viewport; v; v = ui->nodes[v].viewport) {
		struct layout_node *l = &ui->layout[v];
		float old = l->scroll->offset;
		if (y < l->y)
			move_view(l->scroll, y - l->y);
		else if (y + h > l->y + l->height)
			move_view(l->scroll, y + h - l->y - l->height);
		y -= l->scroll->offset - old;
	}
}

static float thumb_height(const struct layout_node *l)
{
	float h = l->height;
	return fminf(h * 0.8f, fmaxf(16, h * h / (h + l->scroll->max)));
}

static float thumb_top(const struct layout_node *l)
{
	return l->y + (l->height - thumb_height(l)) * l->scroll->offset /
			      l->scroll->max;
}

bool sw__scroll_press(sw_ui *ui)
{
	for (struct viewport *v = ui->views; v; v = v->next) {
		const struct layout_node *l = &ui->layout[v->node];
		if (v->scroll.max <= 0 || !points_at(ui, v->node) ||
		    ui->pointer_x < l->x + view_width(l))
			continue;
		float inset = ui->pointer_y - thumb_top(l);
		if (inset < 0 || inset >= thumb_height(l)) {
			move_view(&v->scroll,
				  inset < 0 ? -l->height : l->height);
		} else {
			ui->drag_view = v->identity;
			ui->drag_inset = inset;
		}
		return true;
	}
	return false;
}

bool sw__scroll_drag(sw_ui *ui)
{
	for (struct viewport *v = ui->views; v; v = v->next) {
		if (v->identity != ui->drag_view)
			continue;
		const struct layout_node *l = &ui->layout[v->node];
		float travel = l->height - thumb_height(l);
		if (travel <= 0)
			break;
		float pos = ui->pointer_y - ui->drag_inset - l->y;
		return move_view(&v->scroll, pos * v->scroll.max / travel -
						     v->scroll.offset);
	}
	return false;
}

static bool hovered(const sw_ui *ui, int id)
{
	return !ui->nodes[id].disabled && points_at(ui, id);
}

static void paint_button(sw_ui *ui, int id)
{
	const struct node *n = &ui->nodes[id];
	const uint32_t *colors = ui->theme->colors;
	struct rect r = node_rect(ui, id);
	float radius = scaled(ui, n->radius >= 0 ? n->radius :
						   (float)ui->theme->radius);
	bool hover = hovered(ui, id) && (ui->pressed == UI_NO_WIDGET ||
					 ui->pressed == n->identity);
	bool down = hover && ui->pressed == n->identity;
	int border = iround(scaled(ui, 1));
	uint32_t face = 0, line = 0, text;

	border = border < 1 ? 1 : border;
	if (n->variant == VARIANT_OUTLINE) {
		/* A line in the colour; filled with it on hover. */
		uint32_t color = n->has_bg ? n->bg : n->parent_content;
		uint32_t on = n->has_bg ? n->bg_content : n->parent_surface;
		line = color;
		face = hover ? (down ? mix(color, on, 48) : color) :
			       n->parent_surface;
		text = hover ? on : n->has_text ? n->text : color;
	} else if (n->variant == VARIANT_GHOST) {
		/* Just text, with a faint face on hover. */
		text = n->has_text ? n->text :
		       n->has_bg   ? n->bg :
				     n->parent_content;
		face = hover ? with_alpha(text, down ? 0x3d : 0x1f) : 0;
	} else {
		uint32_t bg = n->has_bg ? n->bg : colors[SW_NEUTRAL];
		uint32_t on = n->has_bg ? n->bg_content :
					  colors[SW_NEUTRAL_CONTENT];
		face = down ? mix(bg, on, 60) : hover ? mix(bg, on, 30) : bg;
		text = n->has_text ? n->text : on;
		line = n->has_bg ? 0 : mix(bg, on, 64);
	}

	if (n->disabled) {
		/* Use the surrounding surface's contrast even for accent buttons. */
		uint32_t bg = n->parent_surface, fg = n->parent_content;
		if (n->variant == VARIANT_SOLID)
			face = mix(bg, fg, 28);
		if (line)
			line = mix(bg, fg, 64);
		text = mix(bg, fg, 156);
	}

	if (line) {
		struct rect inner = { r.x + border, r.y + border,
				      r.w - 2 * border, r.h - 2 * border };
		canvas_fill_rounded(&ui->canvas, r, radius, line);
		canvas_fill_rounded(&ui->canvas, inner, radius - (float)border,
				    face);
	} else if (face) {
		canvas_fill_rounded(&ui->canvas, r, radius, face);
	}

	const char *label = text_at(ui, n->text_at);
	use_text_size(ui, n->text_px);
	int width = canvas_text_width(ui->font, label) + (n->bold ? 1 : 0);
	int pad = iround(scaled(ui, (float)sizes[n->size].padding));
	int x = n->align == ALIGN_LEFT	? r.x + pad :
		n->align == ALIGN_RIGHT ? r.x + r.w - pad - width :
					  r.x + (r.w - width) / 2;
	paint_text(ui, x, r, label, n->text_px, n->bold, text, true);
}

/* The built-in font is monospaced. Byte offsets stay in the editor,
 * columns are only used for hit testing and painting. */
static int column(const char *text, size_t offset)
{
	const char *p = text;
	int col = 0;
	while (p < text + offset && utf8_next(&p))
		col++;
	return col;
}

static int field_pad(sw_ui *ui, const struct node *n)
{
	return iround(scaled(ui, (float)sizes[n->size].padding));
}

static void input_hit(sw_ui *ui, int id, struct hit *h)
{
	const struct node *n = &ui->nodes[id];
	use_text_size(ui, n->text_px);
	int advance = tiny_font_metrics(ui->font).advance;
	int pad = field_pad(ui, n), scroll = 0;
	if (ui->focus == n->identity) {
		const char *text = text_at(ui, n->text_at);
		int visible = (node_rect(ui, id).w - 2 * pad - 2) / advance;
		if (visible < 0)
			visible = 0;
		int caret = column(text, ui->editor.cursor);
		scroll = ui->editor.scroll;
		int end = canvas_text_width(ui->font, text) / advance;
		if (scroll > end - visible)
			scroll = end - visible;
		if (scroll < caret - visible)
			scroll = caret - visible;
		if (scroll > caret)
			scroll = caret;
		if (scroll < 0)
			scroll = 0;
		ui->editor.scroll = scroll;
	}
	h->advance = to_logical(ui, advance);
	h->inset = to_logical(ui, pad - scroll * advance);
}

static void paint_input(sw_ui *ui, int id)
{
	const struct node *n = &ui->nodes[id];
	struct rect r = node_rect(ui, id);
	const uint32_t *colors = ui->theme->colors;
	bool active = ui->focus == n->identity;
	float radius = scaled(ui, n->radius >= 0 ? n->radius :
						   (float)ui->theme->radius);
	int border = iround(scaled(ui, active ? 2 : 1));
	uint32_t bg = n->has_bg ? n->bg : colors[SW_BASE_200];
	uint32_t fg = n->has_text || n->has_bg ? n->content :
						 colors[SW_BASE_CONTENT];
	canvas_fill_rounded(&ui->canvas, r, radius,
			    colors[active ? SW_PRIMARY : SW_BASE_300]);
	struct rect inner = { r.x + border, r.y + border, r.w - 2 * border,
			      r.h - 2 * border };
	if (inner.w <= 0 || inner.h <= 0)
		return;
	canvas_fill_rounded(&ui->canvas, inner, fmaxf(0, radius - border), bg);
	int pad = field_pad(ui, n);
	if (r.w <= 2 * pad)
		return;
	struct canvas saved = ui->canvas;
	ui->canvas.clipped = true;
	ui->canvas.clip =
		(struct rect){ r.x + pad, inner.y, r.w - 2 * pad, inner.h };
	ui->canvas.clip_radius = 0;
	use_text_size(ui, n->text_px);
	const char *text = text_at(ui, n->text_at);
	int advance = tiny_font_metrics(ui->font).advance;
	int x = r.x + pad;
	if (active) {
		x -= ui->editor.scroll * advance;
		int a = x + column(text, ui->editor.anchor) * advance;
		int b = x + column(text, ui->editor.cursor) * advance;
		if (a != b)
			canvas_fill(&ui->canvas,
				    (struct rect){ a < b ? a : b, inner.y + 2,
						   abs(a - b), inner.h - 4 },
				    mix(bg, colors[SW_PRIMARY], 110));
		if (!ui->caret_hidden)
			canvas_fill(&ui->canvas,
				    (struct rect){ b, inner.y + 2,
						   iround(scaled(ui, 1)),
						   inner.h - 4 },
				    fg);
	}
	paint_text(ui, x, r, text, n->text_px, n->bold, fg, true);
	ui->canvas = saved;
}

static void paint_progress(sw_ui *ui, int id)
{
	const struct node *n = &ui->nodes[id];
	struct rect r = node_rect(ui, id);
	float radius = n->radius >= 0 ? scaled(ui, n->radius) : r.h / 2.0f;
	uint32_t fill = n->has_bg ? n->bg : ui->theme->colors[SW_PRIMARY];
	struct rect level = r;

	canvas_fill_rounded(&ui->canvas, r, radius,
			    with_alpha(n->parent_content, 0x33));
	level.w = iround((float)r.w * n->value / 100);
	if (level.w > 0) {
		/* Clip to the track, so a short level keeps the track's ends. */
		struct canvas saved = ui->canvas;
		ui->canvas.clipped = true;
		ui->canvas.clip = r;
		ui->canvas.clip_radius = radius;
		canvas_fill(&ui->canvas, level, fill);
		ui->canvas = saved;
	}
}

static void paint_range(sw_ui *ui, int id)
{
	const struct node *n = &ui->nodes[id];
	struct rect r = node_rect(ui, id), track = r, thumb = r;
	uint32_t fill = n->disabled ?
				mix(n->parent_surface, n->parent_content, 100) :
			n->has_bg ? n->bg :
				    ui->theme->colors[SW_PRIMARY];

	thumb.w = r.h < r.w ? r.h : r.w;
	thumb.x += iround((float)(r.w - thumb.w) * n->value / 100);
	track.h = iround((float)r.h * 0.4f);
	track.y += (r.h - track.h) / 2;
	float radius = (float)track.h / 2;
	canvas_fill_rounded(&ui->canvas, track, radius,
			    with_alpha(n->parent_content, 0x33));
	track.w = thumb.x + thumb.w / 2 - r.x;
	canvas_fill_rounded(&ui->canvas, track, radius, fill);
	canvas_fill_rounded(&ui->canvas, thumb, (float)thumb.w / 2, fill);
	int inset = iround((float)thumb.w * 0.3f);
	struct rect dot = { thumb.x + inset, thumb.y + inset,
			    thumb.w - 2 * inset, thumb.h - 2 * inset };
	canvas_fill_rounded(&ui->canvas, dot, (float)dot.w / 2,
			    n->parent_surface);
}

/* The public canvas is the first member so the callback can pass it
 * back to sw_canvas_fill without exposing the window's pixels. */
struct paint_target {
	sw_canvas canvas;
	struct canvas *dest;
	int x, y;
};

void sw_canvas_fill(const sw_canvas *canvas, sw_rect r, uint32_t argb)
{
	const struct paint_target *target = (const struct paint_target *)canvas;
	int x = r.x < 0 ? 0 : r.x, y = r.y < 0 ? 0 : r.y;
	int64_t right = (int64_t)r.x + r.w, bottom = (int64_t)r.y + r.h;
	if (right > canvas->width) {
		right = canvas->width;
	}
	if (bottom > canvas->height) {
		bottom = canvas->height;
	}
	if (right <= x || bottom <= y) {
		return;
	}
	canvas_fill(target->dest,
		    (struct rect){ target->x + x, target->y + y, (int)right - x,
				   (int)bottom - y },
		    argb);
}

static void paint_node(sw_ui *ui, int id)
{
	const struct node *n = &ui->nodes[id];
	struct rect r = node_rect(ui, id);

	if (n->has_bg && n->kind != K_BUTTON && n->kind != K_INPUT &&
	    n->kind != K_PROGRESS && n->kind != K_CUSTOM &&
	    n->kind != K_RANGE) {
		canvas_fill_rounded(&ui->canvas, r,
				    scaled(ui, n->radius > 0 ? n->radius : 0),
				    n->bg);
	}
	const struct layout_node *box = &ui->layout[id];
	if (box->scroll && box->scroll->max > 0 &&
	    box->width >= SCROLL_GUTTER) {
		struct rect thumb = to_buffer(ui, box->x + box->width - 8,
					      thumb_top(box), 4,
					      thumb_height(box));
		canvas_fill_rounded(&ui->canvas, thumb, scaled(ui, 2),
				    ui->theme->colors[SW_MUTED]);
	}
	switch (n->kind) {
	case K_LABEL: {
		const struct layout_node *l = &ui->layout[id];
		struct rect inner = to_buffer(
			ui, l->x + l->pad[LAYOUT_LEFT],
			l->y + l->pad[LAYOUT_TOP],
			l->width - l->pad[LAYOUT_LEFT] - l->pad[LAYOUT_RIGHT],
			l->height - l->pad[LAYOUT_TOP] - l->pad[LAYOUT_BOTTOM]);
		const char *text = text_at(ui, n->text_at);
		int x = inner.x;
		if (l->shrinks && paint_truncated(ui, n, inner)) {
			break;
		}
		if (n->align == ALIGN_CENTER || n->align == ALIGN_RIGHT) {
			use_text_size(ui, n->text_px);
			int width = canvas_text_width(ui->font, text) +
				    (n->bold ? 1 : 0);
			x += n->align == ALIGN_RIGHT ? inner.w - width :
						       (inner.w - width) / 2;
		}
		paint_text(ui, x, inner, text, n->text_px, n->bold, n->content,
			   false);
		break;
	}
	case K_INPUT:
		paint_input(ui, id);
		break;
	case K_BUTTON:
		paint_button(ui, id);
		break;
	case K_RANGE:
		paint_range(ui, id);
		break;
	case K_PROGRESS:
		paint_progress(ui, id);
		break;
	case K_CUSTOM: {
		if (r.w <= 0 || r.h <= 0) {
			break;
		}
		struct paint_target target = {
			.canvas = { r.w, r.h,
				    n->has_bg ? n->bg :
						ui->theme->colors[SW_PRIMARY],
				    n->parent_content,
				    ui->theme->colors[SW_BASE_300] },
			.dest = &ui->canvas,
			.x = r.x,
			.y = r.y
		};
		n->paint(&target.canvas,
			 n->bytes ? ui->arena + n->data_at : NULL, n->bytes);
		break;
	}
	default:
		break;
	}
}

/* Custom drawing, relative to its node. */
static struct rect custom_rect(const sw_ui *ui, const struct paint *p)
{
	const struct layout_node *l = &ui->layout[p->node];
	return to_buffer(ui, l->x + (float)p->r.x, l->y + (float)p->r.y,
			 (float)p->r.w, (float)p->r.h);
}

/* Damage snapshots use layout order independently of input identity. No pixel copies. */
struct snapshot {
	struct rect bounds;
	uint32_t version;
	int parent;
	unsigned char kind;
	bool cached, hover, down, background, disabled, overflow_y;
	struct layout_scroll scroll;
	int told_w, told_h;
};

static struct rect intersect(struct rect a, struct rect b)
{
	int x = a.x > b.x ? a.x : b.x, y = a.y > b.y ? a.y : b.y;
	int right = a.x + a.w < b.x + b.w ? a.x + a.w : b.x + b.w;
	int bottom = a.y + a.h < b.y + b.h ? a.y + a.h : b.y + b.h;
	return (struct rect){ x, y, right > x ? right - x : 0,
			      bottom > y ? bottom - y : 0 };
}

static bool empty(struct rect r)
{
	return r.w <= 0 || r.h <= 0;
}

static void damage(struct frame_cache *c, struct rect r)
{
	struct rect full = { 0, 0, c->width, c->height };
	r = intersect(r, full);
	if (empty(r)) {
		return;
	}
	for (int i = 0; i < c->damage_count; i++) {
		struct rect overlap = intersect(c->damage[i], r);
		if (overlap.w == r.w && overlap.h == r.h) {
			return;
		}
	}
	if (c->damage_count == MAX_DAMAGE) {
		c->damage[0] = full;
		c->damage_count = 1;
	} else {
		c->damage[c->damage_count++] = r;
	}
}

/* Keep the sizes for sw_space to return next frame, and ask for that frame if
 * any was drawn at another size. */
static void keep_sizes(sw_ui *ui)
{
	enum { TRIES = 4 }; /* an app may never settle: r.w can change r.w */
	bool wrong = false;

	ui->size_count = ui->next_size = 0;
	for (int id = 1; id < ui->count; id++) {
		const struct node *n = &ui->nodes[id];
		if (!n->sized)
			continue;
		struct space_size size = { .id = n->identity,
					   .w = iround(ui->layout[id].width),
					   .h = iround(ui->layout[id].height) };
		wrong |= size.w != n->told_w || size.h != n->told_h;
		reserve((void **)&ui->sizes, &ui->size_capacity,
			ui->size_count + 1, sizeof *ui->sizes);
		ui->sizes[ui->size_count++] = size;
	}
	if (!wrong || ui->width != ui->resized_width ||
	    ui->height != ui->resized_height)
		ui->resizes = 0;
	ui->resized_width = ui->width;
	ui->resized_height = ui->height;
	if (wrong && ui->resizes < TRIES) {
		ui->resizes++;
		ui->acted = true;
	}
}

static void prepare_damage(sw_ui *ui, struct frame_cache *c)
{
	int width = ui->canvas.width, height = ui->canvas.height;
	bool full = !ui->has_cache || c->count != ui->count ||
		    c->width != width || c->height != height ||
		    c->scale != ui->scale120 ||
		    c->theme.radius != ui->theme->radius ||
		    memcmp(c->theme.colors, ui->theme->colors,
			   sizeof c->theme.colors);
	c->width = width;
	c->height = height;
	c->scale = ui->scale120;
	c->theme = *ui->theme;
	c->damage_count = 0;
	c->count = ui->has_cache ? ui->count : 0;
	reserve((void **)&c->nodes, &c->capacity, c->count, sizeof *c->nodes);
	for (int i = 0; i < c->count; i++) {
		struct node *n = &ui->nodes[i];
		int parent = ui->layout[i].parent;
		struct rect r = node_rect(ui, i);
		bool hover = n->kind == K_BUTTON && hovered(ui, i) &&
			     (ui->pressed == UI_NO_WIDGET ||
			      ui->pressed == n->identity);
		struct snapshot next = { .bounds = r,
					 .version = n->version,
					 .parent = parent,
					 .kind = n->kind,
					 .cached = n->cached,
					 .disabled = n->disabled,
					 .told_w = n->told_w,
					 .told_h = n->told_h,
					 .hover = hover,
					 .down = hover &&
						 ui->pressed == n->identity,
					 .background = n->has_bg };
		next.overflow_y = n->overflow_y;
		if (n->overflow_y)
			next.scroll = *ui->layout[i].scroll;
		struct snapshot *old = &c->nodes[i];
		if (!full) {
			if (old->kind != n->kind || old->parent != parent ||
			    old->cached != n->cached ||
			    old->background != n->has_bg ||
			    old->overflow_y != n->overflow_y) {
				full = true;
			} else if (memcmp(&old->bounds, &r, sizeof r)) {
				/* Moving a cache may expose the old background. */
				if (n->cached || !n->owner) {
					full = true;
				} else {
					damage(c, ui->nodes[n->owner].region);
				}
			} else if (n->overflow_y &&
				   (old->scroll.offset != next.scroll.offset ||
				    old->scroll.max != next.scroll.max)) {
				/* The thumb also moves when only descendants change. */
				damage(c, r);
			} else if (n->owner) {
				if (n->kind == K_INPUT ||
				    old->version != next.version ||
				    old->disabled != next.disabled ||
				    old->told_w != next.told_w ||
				    old->told_h != next.told_h ||
				    old->hover != next.hover ||
				    old->down != next.down) {
					damage(c, ui->nodes[n->owner].region);
				}
			} else if (n->kind == K_SPACE ||
				   ((n->kind == K_BUTTON ||
				     n->kind == K_LABEL) &&
				    ((ui->layout[i].natural_w >
					      ui->layout[i].width &&
				      !ui->layout[i].shrinks) ||
				     ui->layout[i].natural_h >
					     ui->layout[i].height))) {
				/* Uncached custom paint and overflowing text can extend outside their layout boxes. */
				full = true;
			} else if (i &&
				   (n->has_bg || (!ui->layout[i].container &&
						  n->kind != K_SPACER))) {
				damage(c, r);
			}
		}
		*old = next;
	}
	if (full) {
		c->damage_count = 0;
		damage(c, (struct rect){ 0, 0, width, height });
	}
}

/* Intersect the damage region with each viewport. Keep the separate
 * rounded clip used by custom drawings intact. */
static bool clip_to_views(sw_ui *ui, const struct paint *p)
{
	int v = ui->nodes[p->node].viewport;
	if (!v)
		return true;
	struct canvas *c = &ui->canvas;
	struct rect clip = c->limited ?
				   c->limit :
				   (struct rect){ 0, 0, c->width, c->height };
	for (; v; v = ui->nodes[v].viewport) {
		const struct layout_node *l = &ui->layout[v];
		clip = intersect(clip, to_buffer(ui, l->x, l->y, view_width(l),
						 l->height));
	}
	if (empty(clip))
		return false;
	c->limited = true;
	c->limit = clip;
	if (p->type != P_NODE)
		return true;
	struct rect r = node_rect(ui, p->node);
	return r.y < clip.y + clip.h && r.y + r.h > clip.y;
}

static void paint_all(sw_ui *ui)
{
	struct canvas saved = ui->canvas;
	for (int i = 0; i < ui->paint_count; i++) {
		const struct paint *p = &ui->paint[i];
		if ((ui->has_cache || ui->views) && p->type != P_CLIP_BEGIN &&
		    p->type != P_CLIP_END) {
			int owner = ui->nodes[p->node].owner;
			ui->canvas.limit = saved.limit;
			ui->canvas.limited = saved.limited;
			if (!clip_to_views(ui, p))
				continue;
			if (owner) {
				struct rect region = ui->nodes[owner].region;
				if (ui->canvas.limited) {
					region = intersect(region,
							   ui->canvas.limit);
				}
				if (empty(region)) {
					continue;
				}
				ui->canvas.limited = true;
				ui->canvas.limit = region;
			}
		}
		switch (p->type) {
		case P_NODE:
			paint_node(ui, p->node);
			break;
		case P_FILL:
			canvas_fill_rounded(&ui->canvas, custom_rect(ui, p),
					    scaled(ui, (float)p->radius),
					    p->argb);
			break;
		case P_TEXT: {
			struct rect at = custom_rect(ui, p);
			use_text_size(ui, TEXT_PX);
			canvas_text(&ui->canvas, ui->font, at.x,
				    at.y + tiny_font_metrics(ui->font).ascender,
				    text_at(ui, p->text_at), p->argb);
			break;
		}
		case P_CLIP_BEGIN:
			ui->canvas.clipped = true;
			ui->canvas.clip = custom_rect(ui, p);
			ui->canvas.clip_radius = scaled(ui, (float)p->radius);
			break;
		case P_CLIP_END:
			ui->canvas.clipped = false;
			break;
		}
	}
	ui->canvas = saved;
}

static const char *layout_name(const sw_ui *ui, int id)
{
	const struct layout_node *l = &ui->layout[id];

	if (ui->nodes[id].kind != K_DIV) {
		return kind_names[ui->nodes[id].kind];
	}
	return l->columns > 0 ? "grid" : l->dir == LAYOUT_ROW ? "row" : "col";
}

static void dump_layout(const sw_ui *ui)
{
	fprintf(stderr, "swan: layout\n");
	for (int i = 0; i < ui->count; i++) {
		const struct layout_node *l = &ui->layout[i];
		int depth = 0;
		for (int p = l->parent; p != LAYOUT_NONE;
		     p = ui->layout[p].parent) {
			depth++;
		}
		fprintf(stderr, "  %*s%s", depth * 2, "", layout_name(ui, i));
		if (ui->nodes[i].text_at != NO_TEXT) {
			fprintf(stderr, " \"%s\"",
				text_at(ui, ui->nodes[i].text_at));
		}
		fprintf(stderr, " at %g,%g size %g x %g\n", (double)l->x,
			(double)l->y, (double)l->width, (double)l->height);
	}
}

void ui_render(sw_ui *ui, uint32_t *pixels, int width, int height)
{
	ui_render_cached(ui, pixels, width, height, NULL);
}

static struct hit *hit_under(const sw_ui *ui)
{
	uint64_t id = ui->pointer_inside ?
			      ui_widget_at(ui, ui->pointer_x, ui->pointer_y) :
			      UI_NO_WIDGET;
	for (int i = ui->last_hit_count - 1; id && i >= 0; i--) {
		if (ui->last_hits[i].id == id)
			return &ui->last_hits[i];
	}
	return NULL;
}

static bool is_node(const sw_ui *ui, int node, uint64_t id)
{
	for (int i = 0; i < ui->last_hit_count; i++) {
		if (ui->last_hits[i].node == node)
			return ui->last_hits[i].id == id;
	}
	return false;
}

/* The pointer is over the topmost widget there and every div around it, as
 * with :hover in CSS. A widget that is held keeps it from the others. Call
 * before a new frame replaces the nodes. */
static void find_over(sw_ui *ui)
{
	const struct hit *top = hit_under(ui);

	int from = top ? top->node : 0;

	if (ui->pressed) {
		while (from && !is_node(ui, from, ui->pressed))
			from = ui->layout[from].parent;
	}
	for (int i = 0; i < ui->last_hit_count; i++) {
		struct hit *hit = &ui->last_hits[i];
		int node = from;
		while (node > hit->node)
			node = ui->layout[node].parent;
		hit->over = node && node == hit->node;
	}
	uint64_t id = top ? top->id : UI_NO_WIDGET;
	if (id != ui->top)
		ui->stirred = true;
	ui->top = id;
}

/* The widget with sw_s.pointer that a right click or the wheel goes to: the
 * topmost one there, or else the nearest div around it. */
static const struct hit *pointer_target(const sw_ui *ui)
{
	const struct hit *top = hit_under(ui);

	for (int node = top ? top->node : 0; node > 0;
	     node = ui->layout[node].parent) {
		for (int i = 0; i < ui->last_hit_count; i++) {
			const struct hit *hit = &ui->last_hits[i];
			if (hit->node == node && hit->pointer)
				return hit;
		}
	}
	return NULL;
}

static void build_frame(sw_ui *ui)
{
	find_over(ui);
	ui->old_views = reverse_views(ui->views);
	ui->views = NULL;
	ui->has_cache = false;
	if (ui->next_theme) {
		ui->theme = ui->next_theme;
		ui->next_theme = NULL;
	}
	ui->count = 0;
	ui->paint_count = 0;
	ui->arena_used = 0;
	ui->hit_count = 0;
	ui->has_inputs = ui->submitted = false;
	ui->previous_editor = ui->editor;
	ui->editor = (struct editor){ 0 };
	ui->site_count = 0;
	if (ui->sites)
		memset(ui->sites, 0,
		       (size_t)ui->site_capacity * sizeof *ui->sites);
	ui->scope[0] = UINT64_C(14695981039346656037);
	ui->depth = 0;
	ui->clip_open = false;
	ui->acted = false;

	/* The window: a column with padding, the size of the window. */
	int root = add_node(ui, K_ROOT, "swan");
	struct layout_node *l = &ui->layout[root];
	l->container = true;
	l->items = LAYOUT_STRETCH;
	l->gap = DEFAULT_GAP;
	l->w_mode = ui->width ? LAYOUT_FIXED : LAYOUT_AUTO;
	l->h_mode = ui->height ? LAYOUT_FIXED : LAYOUT_AUTO;
	l->w = (float)ui->width;
	l->h = (float)ui->height;
	for (int side = 0; side < 4; side++) {
		l->pad[side] = ROOT_PADDING;
	}
	ui->stack[ui->depth++] = root;

#ifdef SWAN_BACKDROP
	ui->input_blocked = false;
#endif
	ui->in_frame = true;
	if (ui->app->draw) {
		ui->app->draw(ui, ui->app->state);
	} else {
		sw_div(ui, sw_s.grow(1), sw_s.items.center,
		       sw_s.justify.center) {
			sw_div(ui, sw_s.flex_row, sw_s.p(2), sw_s.bg.base_200) {
				sw_label(ui, ui->name);
			}
		}
	}
	ui->in_frame = false;
#ifdef SWAN_BACKDROP
	if (ui->input_blocked) {
		ui->has_inputs = false;
		/* The overlay can cover cached regions and change on every frame. */
		ui->has_cache = false;
	}
#endif
	for (struct viewport *v = ui->old_views; v; v = v->next)
		if (v->identity == ui->drag_view)
			ui->drag_view = 0;
	free_views(ui->old_views);
	ui->old_views = NULL;

	if (ui->clip_open) {
		misuse("sw_clip_begin",
		       "clip still active at the end of draw; call sw_clip_end");
	}
	if (ui->depth > 1) {
		if (ui->keyed[1])
			misuse("draw",
			       "key still open at the end of draw; call sw_key_end");
		misuse("draw",
		       "a div is still open at the end of draw; a return, break or "
		       "goto inside sw_div(ui) { } skips its close, so call "
		       "sw_div_end first");
	}

	clear_events(ui);
	if (ui->focus != ui->editor.id)
		ui->focus = UI_NO_WIDGET;
	layout_measure(ui->layout, ui->count);
}

/* Only the first frame determines the requested size. A real configure
 * can still change it, so draw again with the actual bounds for painting. */
void sw__fit(sw_ui *ui)
{
	if (ui->width && ui->height)
		return;
	build_frame(ui);
	/* The measured tree may differ from the first visible frame. */
	ui->autofocus = 0;
	const struct layout_node *root = &ui->layout[0];
	if (!ui->width)
		ui->width = ui->fitted_width =
			(int)ceilf(fminf(root->natural_w, 16384));
	if (!ui->height)
		ui->height = ui->fitted_height =
			(int)ceilf(fminf(root->natural_h, 16384));
}

void ui_render_cached(sw_ui *ui, uint32_t *pixels, int width, int height,
		      struct frame_cache *cache)
{
	build_frame(ui);
	ui->canvas = (struct canvas){ .pixels = pixels,
				      .width = width,
				      .height = height };
	layout_arrange(ui->layout, ui->count, 0, 0, (float)ui->width,
		       (float)ui->height);
	if (ui->autofocus > 0) {
		int id = ui->autofocus;
		const struct node *n = &ui->nodes[id];
		size_t end = strlen(text_at(ui, n->text_at));
		ui->focus = n->identity;
		ui->editor = (struct editor){ .id = ui->focus,
					      .cursor = end,
					      .anchor = end };
		if (n->viewport) {
			sw__reveal(ui, id);
			layout_arrange(ui->layout, ui->count, 0, 0,
				       (float)ui->width, (float)ui->height);
		}
	}
	ui->autofocus = -1;
	for (struct viewport *v = ui->views; v; v = v->next) {
		if (v->current && v->current_id != v->shown_id) {
			sw__reveal(ui, v->current);
			layout_arrange(ui->layout, ui->count, 0, 0,
				       (float)ui->width, (float)ui->height);
		}
		v->shown_id = v->current_id;
	}
	keep_sizes(ui);
	if (ui->debug_layout) {
		dump_layout(ui);
	}

	/* Hits must survive even a frame with no painting. */
	bool pressed_present = false;
	for (int id = 1; id < ui->count; id++) {
		if (ui->has_cache) {
			struct node *n = &ui->nodes[id];
			int parent = ui->nodes[ui->layout[id].parent].owner;
			n->owner = n->cached ? id : parent;
			if (n->cached) {
				n->region = intersect(
					node_rect(ui, id),
					(struct rect){ 0, 0, width, height });
				if (parent) {
					n->region = intersect(
						n->region,
						ui->nodes[parent].region);
				}
			}
		}
#ifdef SWAN_BACKDROP
		if (ui->input_blocked)
			continue;
#endif
		if (ui->nodes[id].disabled ||
		    (ui->nodes[id].kind != K_BUTTON &&
		     ui->nodes[id].kind != K_INPUT &&
		     ui->nodes[id].kind != K_RANGE && !ui->nodes[id].pointer)) {
			continue;
		}
		const struct layout_node *l = &ui->layout[id];
		if (ui->nodes[id].identity == ui->pressed)
			pressed_present = true;
		reserve((void **)&ui->hits, &ui->hit_capacity,
			ui->hit_count + 1, sizeof *ui->hits);
		struct hit *hit = &ui->hits[ui->hit_count++];
		*hit = (struct hit){ .node = id,
				     .id = ui->nodes[id].identity,
				     .x = l->x,
				     .y = l->y,
				     .w = l->width,
				     .h = l->height,
				     .pointer = ui->nodes[id].pointer != NULL,
				     .follows =
					     ui->nodes[id].pointer &&
					     (ui->nodes[id].kind == K_SPACE ||
					      ui->nodes[id].kind == K_CUSTOM),
				     .drags = ui->nodes[id].pointer ||
					      ui->nodes[id].kind == K_RANGE,
				     .told = ui->nodes[id].told };
		if (ui->nodes[id].kind == K_INPUT)
			input_hit(ui, id, hit);
	}
	if (!pressed_present)
		ui->pressed = UI_NO_WIDGET;
	if (cache) {
		prepare_damage(ui, cache);
	}
	for (int i = 0; i < (cache ? cache->damage_count : 1); i++) {
		if (cache) {
			struct rect r = cache->damage[i];
			ui->canvas.limited = r.w != width || r.h != height;
			ui->canvas.limit = r;
		}
		canvas_clear(&ui->canvas, ui->theme->colors[SW_BASE_100]);
		paint_all(ui);
	}
	ui->canvas.limited = false;
	tiny_font_end_frame(ui->font); /* free the glyph workspace */

	/* A click on a widget that no longer exists is dropped. */
	ui->released = ui->let_go = UI_NO_WIDGET;
	ui->side_clicked[UI_RIGHT] = ui->side_clicked[UI_MIDDLE] = UI_NO_WIDGET;
	ui->wheel_on = UI_NO_WIDGET;
	ui->side_let_go[UI_RIGHT] = ui->side_let_go[UI_MIDDLE] = UI_NO_WIDGET;
	ui->wheel_x = ui->wheel_y = ui->drag_x = ui->drag_y = 0;
	ui->double_clicked = ui->clicked_mods = false;
	ui->stirred = false;
	reserve((void **)&ui->last_hits, &ui->last_hit_capacity, ui->hit_count,
		sizeof *ui->last_hits);
	if (ui->hit_count) {
		memcpy(ui->last_hits, ui->hits,
		       sizeof *ui->hits * (size_t)ui->hit_count);
	}
	ui->last_hit_count = ui->hit_count;
}

uint64_t ui_widget_at(const sw_ui *ui, int x, int y)
{
	float px = (float)x, py = (float)y;

	/* Last first: a widget comes after the div it is in. */
	for (int i = ui->last_hit_count - 1; i >= 0; i--) {
		const struct hit *h = &ui->last_hits[i];
		if (px >= h->x && px < h->x + h->w && py >= h->y &&
		    py < h->y + h->h && in_views(ui, h->node, px, py)) {
			return h->id;
		}
	}
	return UI_NO_WIDGET;
}

/* The frame says what was held at the click, even if it is let go before. */
static void keep_mods(sw_ui *ui)
{
	ui->click_mods = ui->mods;
	ui->clicked_mods = true;
	ui->stirred = true;
}

static void start_press(sw_ui *ui)
{
	ui->press_x = ui->exact_x;
	ui->press_y = ui->exact_y;
	ui->dragged = false;
	ui->stirred = true;
}

void ui_press(sw_ui *ui, uint64_t id)
{
	ui->pressed = id;
	start_press(ui);
}

void ui_release(sw_ui *ui, uint64_t id, uint32_t ms)
{
	enum { DOUBLE_CLICK_MS = 400 };

	if (id != UI_NO_WIDGET && id == ui->pressed) {
		ui->released = id;
		ui->double_clicked = id == ui->click_id && !ui->dragged &&
				     ms - ui->click_time <= DOUBLE_CLICK_MS;
		/* A third click starts again. */
		ui->click_id =
			ui->double_clicked || ui->dragged ? UI_NO_WIDGET : id;
		ui->click_time = ms;
	}
	ui->let_go = ui->pressed;
	ui->pressed = UI_NO_WIDGET;
	keep_mods(ui);
}

bool ui_move(sw_ui *ui, float x, float y)
{
	enum { SHAKE = 4 }; /* a click may move this far */
	float dx = x - ui->exact_x, dy = y - ui->exact_y;

	ui->exact_x = x;
	ui->exact_y = y;
	ui->pointer_x = (int)floorf(x);
	ui->pointer_y = (int)floorf(y);
	if (dx == 0 && dy == 0)
		return false;
	uint64_t held = ui->pressed ? ui->pressed :
			ui->side_pressed[UI_RIGHT] ?
				      ui->side_pressed[UI_RIGHT] :
				      ui->side_pressed[UI_MIDDLE];
	const struct hit *hit = NULL;
	bool draw = false;
	if (held) {
		ui->drag_x += dx;
		ui->drag_y += dy;
		if (fabsf(x - ui->press_x) > SHAKE ||
		    fabsf(y - ui->press_y) > SHAKE)
			ui->dragged = true;
		for (int i = 0; !hit && i < ui->last_hit_count; i++) {
			if (ui->last_hits[i].id == held)
				hit = &ui->last_hits[i];
		}
		draw = hit && hit->drags;
	} else {
		hit = pointer_target(ui);
		draw = hit && hit->follows;
	}
	if (draw)
		ui->stirred = true;
	return draw;
}

bool ui_side_button(sw_ui *ui, int button, bool pressed)
{
	const struct hit *hit = pointer_target(ui);
	uint64_t id = hit ? hit->id : UI_NO_WIDGET;
	uint64_t held = ui->side_pressed[button];

	if (pressed) {
		ui->side_pressed[button] = id;
		if (id)
			start_press(ui);
		return id != UI_NO_WIDGET;
	}
	ui->side_pressed[button] = UI_NO_WIDGET;
	if (held == UI_NO_WIDGET)
		return false;
	ui->side_let_go[button] = held;
	if (held == id)
		ui->side_clicked[button] = id;
	keep_mods(ui);
	return true;
}

/* A div that scrolls keeps the wheel, even at its end. */
static bool scrolls(const sw_ui *ui, int node)
{
	for (int v = node; v; v = ui->nodes[v].viewport) {
		if (ui->layout[v].scroll && ui->layout[v].scroll->max > 0)
			return true;
	}
	return false;
}

bool ui_wheel(sw_ui *ui, float x, float y)
{
	const struct hit *hit = pointer_target(ui);

	if (hit && scrolls(ui, hit->node))
		y = 0;
	if (!hit || (x == 0 && y == 0))
		return false;
	if (ui->wheel_on != hit->id)
		ui->wheel_x = ui->wheel_y = 0;
	ui->wheel_on = hit->id;
	ui->wheel_x += x;
	ui->wheel_y += y;
	keep_mods(ui);
	return true;
}

bool ui_mods(sw_ui *ui, unsigned mods)
{
	bool changed = mods != ui->mods;

	ui->mods = mods;
	if (!changed || !pointer_target(ui))
		return false;
	ui->stirred = true;
	return true;
}

void ui_leave(sw_ui *ui)
{
	ui->pointer_inside = false;
	ui->drag_view = 0;
	ui->pressed = UI_NO_WIDGET;
	ui->side_pressed[UI_RIGHT] = ui->side_pressed[UI_MIDDLE] = UI_NO_WIDGET;
	ui->stirred = true;
}

void ui_set_scale(sw_ui *ui, unsigned scale120)
{
	ui->scale120 = scale120;
}

bool ui_init(sw_ui *ui, const sw_app *app)
{
	const char *env = getenv("SWAN_THEME");
	const char *debug = getenv("SWAN_DEBUG");

	*ui = (sw_ui){ .app = app,
		       .width = app->width,
		       .height = app->height,
		       .scale120 = 120,
		       .pressed = UI_NO_WIDGET,
		       .released = UI_NO_WIDGET,
		       .draw_node = -1 };
	ui->name = app->name;
	if (!ui->name) {
		ui->name = program_invocation_short_name;
		if (!ui->name || !*ui->name)
			ui->name = "swan";
	}
	ui->debug_layout = debug && strstr(debug, "layout");
	if (env && *env) {
		ui->theme = theme_find(env);
		if (!ui->theme) {
			fprintf(stderr,
				"swan: SWAN_THEME=%s isn't a theme; use one of: %s\n",
				env, theme_names());
			return false;
		}
	} else if (app->custom_theme) {
		ui->theme = app->custom_theme;
	} else if (app->theme) {
		ui->theme = theme_find(app->theme);
		if (!ui->theme) {
			fprintf(stderr,
				"swan: app.theme \"%s\" isn't a theme; use one of: %s\n",
				app->theme, theme_names());
			return false;
		}
	} else {
		ui->theme = theme_find("dark");
	}

	ui->font = tiny_font_open(font_default_data, font_default_size);
	if (!ui->font || !tiny_font_set_size(ui->font, TEXT_PX * 64)) {
		fprintf(stderr,
			"swan: the built-in font is missing or corrupt; rebuild swan\n");
		return false;
	}
	return true;
}

void ui_free(sw_ui *ui)
{
	tiny_font_close(ui->font);
	free_views(ui->views);
	free(ui->layout);
	free(ui->nodes);
	free(ui->paint);
	free(ui->arena);
	clear_events(ui);
	free(ui->events);
	free(ui->sites);
	free(ui->hits);
	free(ui->last_hits);
	free(ui->sizes);
}
