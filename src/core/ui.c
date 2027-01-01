/* The frame: draw calls build a tree of nodes with their styles, then swan
 * lays it out (layout.c) and paints it (canvas.c). Painting after layout means
 * a container's size can depend on what comes after its begin call.
 *
 * Paint order is call order: a container's background, then its children,
 * then whatever comes next. Custom drawing (sw_fill, sw_text, clips) is
 * recorded relative to a node and painted in the same order. */
#define _GNU_SOURCE
#include "ui.h"
#include "font-default.h"
#include "path.h"
#include <errno.h>
#include <limits.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    ROOT_PADDING = 8,
    DEFAULT_GAP = 8,
    TEXT_PX = 14,     /* the default text size */
    TINY_WIDTH = 256, /* Tailwind's 3xs container */
    TINY_HEIGHT = 180,
    NO_TEXT = -1,
    MAX_POINTERS = 4,
};

enum kind {
    K_ROOT,
    K_DIV,
    K_SPACER,
    K_LABEL,
    K_SPACE,
    K_CUSTOM,
    K_INPUT,
};

static const char *const kind_names[] = { "window", "div",    "spacer", "label",
                                          "space",  "custom", "input" };

enum size { SIZE_SM, SIZE_MD, SIZE_LG };
enum align { ALIGN_DEFAULT, ALIGN_LEFT, ALIGN_CENTER, ALIGN_RIGHT };
enum variant { VARIANT_SOLID, VARIANT_OUTLINE, VARIANT_GHOST };

/* Per size of input: height, side padding and text size. */
static const struct {
    int height, padding, text_px;
} sizes[] = {
    [SIZE_SM] = { 24, 8, 12 },
    [SIZE_MD] = { SW_ROW_HEIGHT, 12, 14 },
    [SIZE_LG] = { 40, 16, 16 },
};

struct viewport {
    struct viewport *next;
    uint64_t identity;
    int node;
    struct layout_scroll scroll;
    float wanted; /* the offset before arrange */
    int current;  /* node with sw_s.scroll_into_view(true), or 0 */
    uint64_t current_id, shown_id; /* shown_id: the last one scrolled to */
    /* A sw_textarea with long lines, scrolled sideways. */
    float side, side_max;
};

/* What one sw_state keeps. */
struct memory {
    uint64_t id; /* where it is, and a hash of its type */
    void *bytes; /* on its own, so that it never moves */
    bool used;   /* this frame */
};

/* What a styled sw_space got in the last frame. */
struct space_size {
    uint64_t id;
    int w, h;
};

struct node {
    int viewport; /* nearest scrolling ancestor, or root (0) */
    bool overflow_y;
    /* To fill in, from sw_s.pointer and sw_s.press. A control has its own,
     * and passes on its caller's. */
    sw_pointer *pointers[MAX_POINTERS];
    unsigned char pointer_count;
    bool asks_all;    /* one is from sw_s.pointer */
    int debounce;     /* ms */
    const char *id;   /* from sw_s.id */
    const char *site; /* the line that made it, or NULL */
    bool crowded;     /* ui_report_overflow has something in it already */
    bool w_auto, h_auto;
    uint64_t drawing;   /* a hash of what it looks like */
    bool spills;        /* it may be drawn outside its box */
    bool told;          /* pointer was given something */
    int told_w, told_h; /* the size sw_space returned, if styles may set it */
    bool sized;
    bool asked; /* the same, for sw_div_rect */
    uint64_t identity;
    bool cached;
    uint32_t version;
    int owner;
    struct rect region;
    unsigned char kind, size, variant, text_px;
    unsigned char align;    /* ALIGN_*, or ALIGN_DEFAULT for the kind's own */
    unsigned char bg_alpha; /* from sw_s.bg_opacity */
    bool bold, has_bg, text_px_set, has_text, disabled;
    bool one_line, truncate; /* a label that doesn't wrap */
    bool fit;                /* and gets smaller, from full_px */
    unsigned char full_px;
    bool autofocus;
    bool hidden; /* by sw_s.invisible, here or around it */
    /* A sw_textarea is a div that scrolls, with field, around an input as
     * tall as its text, with many. */
    bool field, many;
    bool sized_by_text, indents;
    unsigned char tab;     /* letters wide */
    int marks, mark_count; /* sw_highlight, in ui->marks */
    /* A label as it would like to be, padding included, and its longest
     * word: what it needs at least. */
    float full_w, full_h, least_w;
    uint32_t bg, bg_content; /* bg_content: text colour on bg */
    uint32_t text;           /* from sw_s.text */
    uint32_t content;        /* the text colour here, and for children */
    uint32_t parent_content;
    /* From sw_s.hover, and whether the mouse is there to show them. */
    bool hovers, hovered, hover_has_bg, hover_has_text, hover_clear;
    uint32_t hover_bg, hover_bg_content, hover_text;
    uint32_t surface; /* the background colour here, painted or inherited */
    uint32_t parent_surface; /* the background colour behind this node */
    struct corners radius;   /* -1: the default for the kind */
    long text_at;            /* arena offset, or NO_TEXT */
    long title_at;           /* the same, for sw_s.title */
    long data_at;
    size_t bytes;
    bool on_surface; /* may be shown on a child surface */
    bool fills;      /* a drawing that covers its box, as shaders do */
    bool moves;      /* it changes with time */
    /* NULL when it is, and the window only leaves a hole for it. */
    void (*paint)(const sw_canvas *, const void *, size_t);
};

enum paint_type {
    P_NODE,
    P_FILL,
    P_BORDER,
    P_LINE,
    P_ARC,
    P_PATH,
    P_TEXT,
    P_TEXT_IN,
    P_CLIP_BEGIN,
    P_CLIP_END
};

struct paint {
    unsigned char type;
    int node;
    sw_rect r; /* relative to node */
    int radius;
    uint32_t argb, line;
    float at[4]; /* P_LINE: x1, y1, x2, y2; P_ARC: from, to */
    float thickness;
    /* P_PATH: path_draw, linked only by an app that calls sw_path. */
    bool (*draw_path)(struct canvas *, const char *, float, float, float, float,
                      uint32_t);
    long text_at;
    unsigned char px, align; /* P_TEXT_IN */
    bool bold;
};

/* Misuse is reported loudly: name the call and the fix, then abort. */
static void misuse(const char *call, const char *fmt, ...) {
    va_list args;

    fprintf(stderr, "swan: %s: ", call);
    va_start(args, fmt);
    vfprintf(stderr, fmt, args);
    va_end(args);
    fputc('\n', stderr);
    abort();
}

static void check_frame(sw_ui *ui, const char *call) {
    if (!ui) {
        misuse(call, "ui is NULL; pass the ui given to your draw function");
    }
    if (!ui->in_frame) {
        misuse(call, "called outside draw; widget calls only work inside the "
                     "draw function");
    }
}

/* Grow *array to hold at least need items of size bytes. */
static void reserve(void **array, int *capacity, int need, size_t size) {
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

static void clear_events(sw_ui *ui, int count) {
    for (int i = 0; i < count; i++)
        free(ui->events[i].paste);
    ui->event_count -= count;
    if (ui->event_count)
        memmove(ui->events, ui->events + count,
                (size_t)ui->event_count * sizeof *ui->events);
    ui->old_events = 0;
}

void ui_queue(sw_ui *ui, uint64_t field, struct edit_event event) {
    reserve((void **)&ui->events, &ui->event_capacity, ui->event_count + 1,
            sizeof *ui->events);
    event.target = field;
    ui->events[ui->event_count++] = event;
}

void ui_edit(sw_ui *ui, struct edit_event event) {
    if (!ui->focus) {
        free(event.paste);
        return;
    }
    if (event.op == EDIT_SUBMIT && !event.far && ui_many_lines(ui)) {
        event.op = EDIT_INSERT;
        memcpy(event.text, "\n", 2);
    }
    ui_queue(ui, ui->focus, event);
    ui->caret_hidden = false;
}

static long arena_push(sw_ui *ui, const void *data, size_t size) {
    const size_t align = _Alignof(max_align_t);
    size_t at = (ui->arena_used + align - 1) & ~(align - 1);
    if (at > SIZE_MAX / 2 || size > SIZE_MAX / 2 - at) {
        misuse("swan", "frame data too large");
    }

    if (at + size > ui->arena_capacity) {
        size_t next = ui->arena_capacity ? ui->arena_capacity * 2 : 4096;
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

static void add_paint(sw_ui *ui, struct paint p) {
    reserve((void **)&ui->paint, &ui->paint_capacity, ui->paint_count + 1,
            sizeof *ui->paint);
    ui->paint[ui->paint_count++] = p;
}

/* Colours. */

static uint32_t mix(uint32_t a, uint32_t b, unsigned t /* 0..256 */) {
    uint32_t out = 0;

    for (int shift = 0; shift < 32; shift += 8) {
        unsigned ca = (a >> shift) & 0xff, cb = (b >> shift) & 0xff;
        out |= ((ca * (256 - t) + cb * t) >> 8) << shift;
    }
    return out;
}

/* The text colour for a background colour: its _CONTENT partner. */
static sw_color content_of(sw_color c) {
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

static uint32_t theme_color(sw_ui *ui, float value, const char *call) {
    int c = (int)value;
    if (value != (float)c || c < 0 || c >= SW_COLOR_COUNT) {
        misuse(call,
               "%g isn't a theme colour; use sw_c.primary, sw_c.base_200 and "
               "so on",
               (double)value);
    }
    return ui->theme->colors[c];
}

/* Text. Sizes are logical pixels; the font works in buffer pixels. */

void sw__text_size(sw_ui *ui, int px) {
    tiny_font_set_size(ui->font, (unsigned)px * 64 * ui->scale120 / 120);
}

static float to_logical(const sw_ui *ui, int buffer_px) {
    return (float)buffer_px * 120 / (float)ui->scale120;
}

static float scaled(const sw_ui *ui, float logical) {
    return logical * (float)ui->scale120 / 120;
}

static float text_width(sw_ui *ui, const char *text, int px, bool bold) {
    sw__text_size(ui, px);
    return to_logical(ui, canvas_text_width(ui->font, text) + (bold ? 1 : 0));
}

static float text_height(sw_ui *ui, int px) {
    struct tiny_font_metrics m =
        tiny_font_metrics_at(ui->font, (unsigned)px * 64 * ui->scale120 / 120);
    return to_logical(ui, m.ascender - m.descender);
}

/* From the top of a line of text to where it stands. */
static float text_ascent(sw_ui *ui, int px) {
    struct tiny_font_metrics m =
        tiny_font_metrics_at(ui->font, (unsigned)px * 64 * ui->scale120 / 120);
    return to_logical(ui, m.ascender);
}

/* Nodes. */

static int add_node(sw_ui *ui, enum kind kind, const char *call) {
    if (ui->count == ui->capacity) {
        reserve((void **)&ui->layout, &ui->capacity, ui->count + 1,
                sizeof *ui->layout);
        /* Both arrays share one capacity; grow nodes to match. */
        struct node *nodes =
            realloc(ui->nodes, (size_t)ui->capacity * sizeof *ui->nodes);
        if (!nodes) {
            misuse(call, "out of memory");
        }
        ui->nodes = nodes;
    }

    int id = ui->count++;
    ui->layout[id] = layout_default();
    uint32_t inherited = id > 0 ? ui->nodes[ui->stack[ui->depth - 1]].content
                                : ui->theme->colors[SW_BASE_CONTENT];
    ui->nodes[id] = (struct node){
        .kind = (unsigned char)kind,
        .size = SIZE_MD,
        .text_px = TEXT_PX,
        .radius = canvas_corners(-1),
        .bg_alpha = 255,
        .text_at = NO_TEXT,
        .title_at = NO_TEXT,
        .content = inherited,
        .parent_content = inherited,
        .surface = id > 0 ? ui->nodes[ui->stack[ui->depth - 1]].surface
                          : ui->theme->colors[SW_BASE_100],
    };
    ui->nodes[id].parent_surface = ui->nodes[id].surface;
    if (id > 0) {
        int parent = ui->stack[ui->depth - 1];
        layout_append(ui->layout, parent, id);
        ui->nodes[id].hidden = ui->nodes[parent].hidden;
        ui->nodes[id].viewport =
            ui->layout[parent].scroll ? parent : ui->nodes[parent].viewport;
    }
    add_paint(ui, (struct paint){ .type = P_NODE, .node = id });
    ui->draw_node = -1;
    return id;
}

static float style_number(sw_style s, const char *call, const char *what) {
    if (!isfinite(s.value) || s.value < 0) {
        misuse(call, "%s is %g; pass a number, 0 or more", what,
               (double)s.value);
    }
    return s.value;
}

static uint64_t next_identity(sw_ui *ui, uint64_t base, bool keyed);
static uint64_t identity(sw_ui *ui, const char *site, enum kind kind);
static void tell_pointer(sw_ui *ui, int id);
static float view_width(const struct layout_node *l);
static const struct hit *last_hit(sw_ui *ui, uint64_t id);
static uint64_t mix_id(uint64_t x);

/* Every item with the style takes a turn, whether its condition holds or not,
 * so items keep their identities as the current one moves. Labels have no
 * identity of their own. */
static void scroll_into_view(sw_ui *ui, int id, bool condition) {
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

static void round_side(struct node *n, unsigned kind, float radius,
                       const char *call) {
    static const unsigned char sides[][2] = {
        [SW__ROUNDED_L - SW__ROUNDED_L] = { TOP_LEFT, BOTTOM_LEFT },
        [SW__ROUNDED_R - SW__ROUNDED_L] = { TOP_RIGHT, BOTTOM_RIGHT },
        [SW__ROUNDED_T - SW__ROUNDED_L] = { TOP_LEFT, TOP_RIGHT },
        [SW__ROUNDED_B - SW__ROUNDED_L] = { BOTTOM_LEFT, BOTTOM_RIGHT },
    };

    if (n->kind == K_SPACE && n->id)
        misuse(call, "sw_s.rounded_l, rounded_r, rounded_t and rounded_b "
                     "aren't for buttons and other controls; use sw_s.rounded");
    for (int i = 0; i < 2; i++)
        n->radius.at[sides[kind - SW__ROUNDED_L][i]] = radius;
}

static void set_hover(sw_ui *ui, struct node *n, sw_style s, const char *call) {
    if (n->kind == K_SPACE && n->id)
        misuse(call, "sw_s.hover isn't for buttons and other controls, which "
                     "have a hover look of their own");
    if (n->field ||
        (n->kind != K_DIV && n->kind != K_LABEL && n->kind != K_SPACE))
        misuse(call, "sw_s.hover is for divs, labels and sw_space");
    n->hovers = true;
    if (s.kind == SW__HOVER_TEXT) {
        n->hover_has_text = true;
        n->hover_text = theme_color(ui, s.value, call);
        return;
    }
    n->hover_has_bg = true;
    n->hover_clear = s.value == -1;
    if (n->hover_clear)
        return;
    n->hover_bg = theme_color(ui, s.value, call);
    n->hover_bg_content = ui->theme->colors[content_of((sw_color)(int)s.value)];
}

/* One style, or each of a bundle's in turn. */
static void apply_style(sw_ui *ui, int id, sw_style s, const char *call) {
    struct layout_node *l = &ui->layout[id];
    struct node *n = &ui->nodes[id];
    bool field = n->kind == K_INPUT || n->field;

    switch (s.kind) {
    case SW__BUNDLE:
        if (!s.list || s.list[0].kind != SW__BUNDLE_START) {
            misuse(call,
                   "an SW_STYLE is gone; it lasts until the end of the block "
                   "it was written in, so don't return one from a function");
        }
        for (int i = 1; i <= s.count; i++) {
            apply_style(ui, id, s.list[i], call);
        }
        break;
    case SW__ARRAY:
        if (s.count && !s.list)
            misuse(call, "styles are missing; pass styles from sw_s");
        for (int i = 0; i < s.count; i++) {
            apply_style(ui, id, s.list[i], call);
        }
        break;
    case SW__DIR:
    case SW__GRID:
        if (!l->container) {
            misuse(call, "sw_s.flex_row, flex_col and grid_cols need a sw_div");
        }
        if (s.kind == SW__GRID && s.value < 1) {
            misuse(call, "sw_s.grid_cols is %g; pass a whole number, 1 or more",
                   (double)s.value);
        }
        l->columns = s.kind == SW__GRID ? (int)s.value : 0;
        l->dir = s.kind == SW__DIR && s.value != 0 ? LAYOUT_ROW : LAYOUT_COL;
        break;
    case SW__W:
        l->w_mode = LAYOUT_FIXED;
        l->w = style_number(s, call, "sw_s.w");
        break;
    case SW__H:
        l->h_mode = LAYOUT_FIXED;
        l->h = style_number(s, call, "sw_s.h");
        break;
    case SW__MIN_W:
        l->floor_w = style_number(s, call, "sw_s.min_w");
        break;
    case SW__MAX_W:
        l->cap_w = style_number(s, call, "sw_s.max_w");
        break;
    case SW__INVISIBLE:
        n->hidden = s.value != 0 || ui->nodes[ui->stack[ui->depth - 1]].hidden;
        break;
    case SW__MIN_H:
        l->floor_h = style_number(s, call, "sw_s.min_h");
        break;
    case SW__MAX_H:
        l->cap_h = style_number(s, call, "sw_s.max_h");
        break;
    case SW__FLEX_WRAP:
        if (!l->container)
            misuse(call, "sw_s.flex_wrap needs a sw_div");
        l->wrap = true;
        break;
    case SW__COL_SPAN:
    case SW__ROW_SPAN:
        if (!(s.value >= 1 && s.value <= 1000) || s.value != floorf(s.value))
            misuse(call,
                   "sw_s.col_span or row_span is %g; pass a whole number, 1 or "
                   "more",
                   (double)s.value);
        *(s.kind == SW__COL_SPAN ? &l->col_span : &l->row_span) = (int)s.value;
        break;
    case SW__W_AUTO:
        l->w_mode = LAYOUT_AUTO;
        n->w_auto = true;
        break;
    case SW__H_AUTO:
        l->h_mode = LAYOUT_AUTO;
        n->h_auto = true;
        break;
    case SW__W_FULL:
        l->w_mode = LAYOUT_FULL;
        break;
    case SW__H_FULL:
        l->h_mode = LAYOUT_FULL;
        break;
    case SW__P:
    case SW__PX:
    case SW__PY:
        if (n->kind == K_SPACE || n->kind == K_CUSTOM)
            misuse(call,
                   "sw_s.p, px and py do nothing on a button or a drawing, "
                   "which has its own; give it a size, such as sw_s.w");
        for (int side = 0; side < 4; side++) {
            bool beside = side == LAYOUT_LEFT || side == LAYOUT_RIGHT;
            if (s.kind == SW__P || (s.kind == SW__PX) == beside)
                l->pad[side] = style_number(s, call, "sw_s.p");
        }
        break;
    case SW__ABSOLUTE:
        l->absolute = true;
        break;
    case SW__LEFT:
    case SW__TOP:
    case SW__RIGHT:
    case SW__BOTTOM:
    case SW__INSET:
        if (!isfinite(s.value))
            misuse(
                call,
                "sw_s.inset, top, right, bottom and left need a finite number");
        for (int side = 0; side < 4; side++) {
            if (s.kind == SW__INSET || s.kind == SW__LEFT + side) {
                l->inset[side] = s.value;
                l->pin |= (unsigned char)(1 << side);
            }
        }
        break;
    case SW__OVERFLOW_Y_AUTO:
        if (!l->container)
            misuse(call, "sw_s.overflow_y_auto needs a sw_div");
        n->overflow_y = true;
        break;
    case SW__POINTER:
    case SW__PRESS:
        if (!s.pointer)
            misuse(call,
                   "sw_s.pointer is NULL; pass the address of a sw_pointer");
        if (n->kind == K_INPUT || n->field)
            misuse(call, "an input keeps the mouse for its text");
        if (n->pointer_count == MAX_POINTERS)
            misuse(call, "more than %d sw_s.pointer on one widget",
                   MAX_POINTERS);
        n->pointers[n->pointer_count++] = s.pointer;
        n->asks_all |= s.kind == SW__POINTER;
        *s.pointer = (sw_pointer){ 0 };
        break;
    case SW__ID:
        n->id = s.id;
        break;
    case SW__TITLE:
        n->title_at =
            s.id && *s.id ? arena_push(ui, s.id, strlen(s.id) + 1) : NO_TEXT;
        break;
    case SW__ICON:
        if (n->kind != K_SPACE)
            misuse(call, "sw_s.icon is for buttons; put a sw_icon next to it");
        break;
    case SW__SCROLL_INTO_VIEW:
        scroll_into_view(ui, id, s.value != 0);
        break;
    case SW__CACHE:
        if (!l->container) {
            misuse(call, "sw_s.cache needs a sw_div");
        }
        n->cached = true;
        n->version = s.version;
        break;
    case SW__GAP:
    case SW__JUSTIFY:
    case SW__ITEMS:
        if (!l->container)
            misuse(
                call,
                "sw_s.gap, justify and items are for what is inside a sw_div");
        if (s.kind == SW__JUSTIFY)
            l->justify = (unsigned char)s.value;
        else if (s.kind == SW__ITEMS)
            l->items = (unsigned char)s.value;
        else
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
    case SW__INTENT:
        /* So a control can pass it on: a div is one if it has an id. */
        if (n->kind != K_SPACE && !(n->kind == K_DIV && n->id)) {
            misuse(call, "sw_s.primary, sw_s.error and so on are for buttons; "
                         "here, use the same name in sw_s.bg or sw_s.text");
        }
        /* fall through */
    case SW__BG:
        n->has_bg = s.value != -1;
        if (n->kind == K_ROOT)
            ui->clear = !n->has_bg;
        if (!n->has_bg)
            break;
        n->bg = theme_color(ui, s.value, call);
        n->bg_content = ui->theme->colors[content_of((sw_color)(int)s.value)];
        break;
    case SW__BG_OPACITY:
        if (!(s.value >= 0 && s.value <= 100))
            misuse(call, "sw_s.bg_opacity is %g; pass 0 to 100",
                   (double)s.value);
        if (n->kind == K_INPUT || n->kind == K_CUSTOM || n->field)
            misuse(call, "sw_s.bg_opacity is for divs, labels and sw_space");
        n->bg_alpha = (unsigned char)(s.value * 2.55f + 0.5f);
        break;
    case SW__TEXT:
        n->has_text = true;
        n->text = theme_color(ui, s.value, call);
        break;
    case SW__ROUNDED:
        n->radius = canvas_corners(style_number(s, call, "sw_s.rounded"));
        break;
    case SW__ROUNDED_L:
    case SW__ROUNDED_R:
    case SW__ROUNDED_T:
    case SW__ROUNDED_B:
        round_side(n, s.kind, style_number(s, call, "sw_s.rounded"), call);
        break;
    case SW__HOVER_BG:
    case SW__HOVER_TEXT:
        set_hover(ui, n, s, call);
        break;
    case SW__DEBOUNCE:
        if (n->kind != K_INPUT || s.ms < 0)
            misuse(call, "sw_s.debounce needs a sw_input and 0 or more ms");
        n->debounce = s.ms;
        break;
    case SW__AUTOFOCUS:
        if (n->kind != K_INPUT && !n->field)
            misuse(call, "sw_s.autofocus needs a sw_input or a sw_textarea");
        n->autofocus = true;
        break;
    case SW__TRUNCATE:
        if (n->kind != K_LABEL)
            misuse(call, "sw_s.truncate is for labels; put it on the sw_label "
                         "with the long text");
        n->one_line = n->truncate = true;
        break;
    case SW__TEXT_FIT:
        if (n->kind != K_LABEL)
            misuse(call, "sw_s.text.fit is for labels");
        n->one_line = n->truncate = n->fit = true;
        break;
    case SW__NOWRAP:
        if (n->kind != K_LABEL && !n->field)
            misuse(call, "sw_s.whitespace_nowrap is for labels and "
                         "sw_textarea; other text is always one line");
        n->one_line = true;
        break;
    case SW__FIELD_SIZING:
        if (!n->field)
            misuse(call, "sw_s.field_sizing_content needs a sw_textarea");
        n->sized_by_text = true;
        break;
    case SW__TAB_SIZE:
        if (!n->field)
            misuse(call, "sw_s.tab_size needs a sw_textarea");
        if (!(s.value >= 1 && s.value <= 32))
            misuse(call, "sw_s.tab_size is %g; pass 1 to 32", (double)s.value);
        n->tab = (unsigned char)s.value;
        n->indents = true;
        break;
    case SW__DISABLED:
        if (field)
            misuse(call,
                   "a text field can't be disabled; show a sw_label instead");
        n->disabled = n->kind == K_SPACE && s.value != 0;
        break;
    case SW__BOLD:
        n->bold = true;
        break;
    case SW__TEXT_SIZE:
        if (!(s.value >= 1 && s.value <= 255)) {
            misuse(call, "text size is %g; pass 1 to 255 px", (double)s.value);
        }
        n->text_px = (unsigned char)s.value;
        n->text_px_set = true;
        break;
    case SW__SIZE:
        n->size = (unsigned char)s.value;
        break;
    case SW__DOTTED:
    case SW__FILLED:
        if (field)
            misuse(call, "sw_s.dotted and filled are for graphs and waveforms");
        break; /* handled by graph and waveform components */
    case SW__VARIANT:
        if (field && s.value == VARIANT_OUTLINE)
            misuse(call, "a text field has an outline already; sw_s.ghost "
                         "takes it away");
        n->variant = (unsigned char)s.value;
        break;
    case SW__TEXT_ALIGN:
        if (n->field)
            misuse(call, "the text of a sw_textarea is always on the left; "
                         "sw_s.text.center and right are for a sw_input");
        n->align = (unsigned char)s.value;
        break;
    default:
        misuse(call, "unknown style %d; use the styles in sw_s", (int)s.kind);
    }
}

/* The colours that the styles come to, once each has been applied. */
static void set_colors(struct node *n) {
    bool edge = n->kind == K_DIV && n->variant == VARIANT_OUTLINE;
    if (n->has_bg && !edge) {
        n->surface = n->bg;
    }
    n->content = n->has_text ? n->text
                 : n->has_bg ? (edge ? n->bg : n->bg_content)
                             : n->parent_content;
    /* Contrast and hover colours are mixed from the solid colour. */
    if (n->has_bg) {
        uint32_t alpha = (n->bg >> 24) * n->bg_alpha / 255;
        n->bg = (n->bg & 0xffffff) | alpha << 24;
        n->has_bg = alpha > 0;
    }
}

/* Once a node with sw_s.hover has its identity. As in tell_pointer, where the
 * mouse is comes from the last frame. */
static void show_hover(sw_ui *ui, int id) {
    struct node *n = &ui->nodes[id];

    if (!n->hovers)
        return;
    const struct hit *hit = last_hit(ui, n->identity);
#ifdef SWAN_BACKDROP
    if (ui->input_blocked)
        hit = NULL;
#endif
    /* One that is off may still be there, for its sw_s.title. */
    n->hovered = hit && hit->over && !n->disabled;
    if (n->hovered && n->hover_has_bg) {
        n->has_bg = !n->hover_clear;
        n->bg = n->hover_bg;
        n->bg_content = n->hover_bg_content;
    }
    if (n->hovered && n->hover_has_text) {
        n->has_text = true;
        n->text = n->hover_text;
    }
    set_colors(n);
}

static void apply_styles(sw_ui *ui, int id, const sw_style *styles, int count,
                         const char *call) {
    const struct layout_node *l = &ui->layout[id];
    struct node *n = &ui->nodes[id];

    if (count < 0 || (count > 0 && !styles)) {
        misuse(call, "styles are missing; pass styles from sw_s");
    }
    for (int i = 0; i < count; i++) {
        apply_style(ui, id, styles[i], call);
    }
    if (n->overflow_y && l->dir == LAYOUT_ROW) {
        misuse(call, "sw_s.overflow_y_auto scrolls children that stack, so it "
                     "can't go with sw_s.flex_row");
    }
    if (!n->hovers) {
        set_colors(n); /* or show_hover does, when it is known */
    }
    if (l->absolute) {
        layout_detach(ui->layout, id);
    } else if (l->pin) {
        misuse(call,
               "sw_s.inset, top, right, bottom and left need sw_s.absolute");
    }
    /* The kinds with a call site of their own do this themselves. */
    if ((n->pointer_count || n->hovers || n->title_at != NO_TEXT) &&
        n->kind != K_DIV && n->kind != K_SPACE) {
        n->identity = identity(ui, "pointer", n->kind);
        tell_pointer(ui, id);
        show_hover(ui, id);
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
static uint64_t mix_id(uint64_t x) {
    x = (x ^ (x >> 30)) * UINT64_C(0xbf58476d1ce4e5b9);
    x = (x ^ (x >> 27)) * UINT64_C(0x94d049bb133111eb);
    x ^= x >> 31;
    return x ? x : 1;
}

static struct occurrence *slot(sw_ui *ui, uint64_t base) {
    unsigned mask = (unsigned)ui->site_capacity - 1;
    unsigned i = (unsigned)base & mask;
    while (ui->sites[i].base && ui->sites[i].base != base)
        i = (i + 1) & mask;
    return &ui->sites[i];
}

static uint64_t next_identity(sw_ui *ui, uint64_t base, bool keyed) {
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

static uint64_t mix_text(uint64_t hash, const char *text) {
    for (; *text; text++)
        hash = (hash ^ (unsigned char)*text) * UINT64_C(1099511628211);
    return hash;
}

static uint64_t identity(sw_ui *ui, const char *site, enum kind kind) {
    uint64_t hash = ui->scope[ui->depth - 1] ^ (uint64_t)kind;
    return next_identity(ui, mix_id(mix_text(hash, site)), false);
}

void sw_key_begin(sw_ui *ui, uint64_t key) {
    check_frame(ui, "sw_key");
    if (ui->depth == UI_MAX_DEPTH)
        misuse("sw_key", "too many nested scopes");
    /* A sw_space in an earlier key has no claim on the state in this one. */
    if (ui->draw_depth > ui->depth)
        ui->draw_depth = ui->depth;
    /* Keep appending children to the same layout parent. */
    ui->stack[ui->depth] = ui->stack[ui->depth - 1];
    ui->scope[ui->depth] =
        next_identity(ui, mix_id(mix_id(ui->scope[ui->depth - 1]) ^ key), true);
    ui->keyed[ui->depth++] = true;
}

void sw_key_end(sw_ui *ui) {
    check_frame(ui, "sw_key_end");
    if (ui->depth <= 1 || !ui->keyed[ui->depth - 1])
        misuse("sw_key_end", "expected an open key scope");
    ui->depth--;
}

/* Reuse only positions present in the previous frame. New views start at
 * zero. Prepending puts nested views first when routing pointer events. */
static void begin_view(sw_ui *ui, int id, uint64_t key) {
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
static struct viewport *reverse_views(struct viewport *view) {
    struct viewport *reversed = NULL;

    while (view) {
        struct viewport *next = view->next;
        view->next = reversed;
        reversed = view;
        view = next;
    }
    return reversed;
}

static void free_views(struct viewport *view) {
    while (view) {
        struct viewport *next = view->next;
        free(view);
        view = next;
    }
}

void sw_div_begin_at(const char *site, sw_ui *ui, const sw_style *styles,
                     int count) {
    check_frame(ui, "sw_div");
    if (ui->depth == UI_MAX_DEPTH) {
        misuse("sw_div", "more than %d divs inside each other", UI_MAX_DEPTH);
    }
    int id = add_node(ui, K_DIV, "sw_div");
    struct layout_node *l = &ui->layout[id];
    l->container = true;
    l->gap = DEFAULT_GAP;
    l->items = LAYOUT_STRETCH; /* like Tailwind: items-stretch */
    apply_styles(ui, id, styles, count, "sw_div");
    const char *own = ui->nodes[id].id;
    ui->nodes[id].site = own ? own : site;
    ui->scope[ui->depth] = identity(ui, ui->nodes[id].site, K_DIV);
    ui->nodes[id].identity = ui->scope[ui->depth];
    tell_pointer(ui, id);
    show_hover(ui, id);
    if (ui->nodes[id].overflow_y)
        begin_view(ui, id, ui->scope[ui->depth]);
    ui->keyed[ui->depth] = false;
    ui->stack[ui->depth++] = id;
}

void sw_div_begin_with(sw_ui *ui, const sw_style *styles, int count) {
    sw_div_begin_at("", ui, styles, count);
}

void sw_div_end(sw_ui *ui) {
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

void sw_spacer(sw_ui *ui) {
    check_frame(ui, "sw_spacer");
    int id = add_node(ui, K_SPACER, "sw_spacer");
    ui->layout[id].grow = 1;
}

/* Widgets. */

static long copy_text(sw_ui *ui, const char *text, const char *call) {
    if (!text) {
        misuse(call, "text is NULL; pass a string, such as \"\"");
    }
    return arena_push(ui, text, strlen(text) + 1);
}

static const char *text_at(const sw_ui *ui, long at) {
    return ui->arena + at;
}

/* A widget's natural size, unless a style set its own. */
static void set_natural(sw_ui *ui, int id, float w, float h) {
    ui->layout[id].natural_w = ui->layout[id].min_w = w;
    ui->layout[id].natural_h = ui->layout[id].min_h = h;
}

/* For widgets with a size of their own (bars, graphs, custom spaces): the
 * natural size is fixed, so items-stretch leaves them alone, as CSS does
 * for <progress> and <img>. W_FULL, H_FULL and GROW still apply. */
static void set_natural_fixed(sw_ui *ui, int id, float w, float h) {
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

/* The lines of a label in room buffer pixels, and how wide the widest is. */
static int count_lines(sw_ui *ui, int id, int room, int *widest) {
    const struct node *n = &ui->nodes[id];
    const char *text = text_at(ui, n->text_at);
    int lines = 0;

    *widest = 0;
    sw__text_size(ui, n->text_px);
    while (text) {
        struct text_line line = canvas_next_line(ui->font, &text, room, n->tab);
        int width = line.width + (n->bold ? 1 : 0);
        *widest = width > *widest ? width : *widest;
        lines++;
    }
    return lines;
}

static float label_height(sw_ui *ui, int id, int lines) {
    const struct layout_node *l = &ui->layout[id];
    return text_height(ui, ui->nodes[id].text_px) * (float)lines +
           l->pad[LAYOUT_TOP] + l->pad[LAYOUT_BOTTOM];
}

/* The buffer pixels a label's lines have to fit in. */
static int label_room(const sw_ui *ui, int id) {
    const struct layout_node *l = &ui->layout[id];
    if (ui->nodes[id].many && ui->nodes[id].one_line)
        return INT_MAX / 2;
    /* The half is for rounding. */
    return (int)floorf(scaled(ui, l->width - l->pad[LAYOUT_LEFT] -
                                      l->pad[LAYOUT_RIGHT]) +
                       0.5f) -
           (ui->nodes[id].bold ? 1 : 0);
}

static void arrange_once(sw_ui *ui) {
    const struct layout_node *root = &ui->layout[0];

    /* An earlier turn may have cut an offset down to a height that didn't
     * have all the lines yet. */
    for (struct viewport *v = ui->views; v; v = v->next)
        v->scroll.offset = v->wanted;
    layout_arrange(ui->layout, ui->count, 0, 0,
                   ui->width ? (float)ui->width : root->natural_w,
                   ui->height ? (float)ui->height : root->natural_h);
}

/* Lay the frame out. How tall a label is depends on how wide it turns out to
 * be, and so does a row with sw_s.flex_wrap, so when one wraps, do it again
 * with the new heights. That can make a list scroll, whose bar then takes some
 * width, so it may take a few turns. */
static void arrange(sw_ui *ui) {
    for (struct viewport *v = ui->views; v; v = v->next)
        v->wanted = v->scroll.offset;
    for (int turn = 0; turn < 4; turn++) {
        bool changed = false;
        arrange_once(ui);
        for (int id = 1; id < ui->count; id++) {
            const struct node *n = &ui->nodes[id];
            struct layout_node *l = &ui->layout[id];
            if (l->wrap && l->dir == LAYOUT_ROW &&
                fabsf(l->width - l->wrap_w) > 0.01f) {
                l->wrap_w = l->width;
                changed = true;
            }
            if ((n->kind != K_LABEL && !n->many) || n->one_line ||
                l->h_mode == LAYOUT_FIXED)
                continue;
            int widest;
            float h = l->width >= n->full_w
                          ? n->full_h
                          : label_height(ui, id,
                                         count_lines(ui, id, label_room(ui, id),
                                                     &widest));
            h = layout_limit_h(l, h);
            if (h != l->natural_h) {
                l->natural_h = l->min_h = h;
                changed = true;
            }
        }
        if (!changed)
            return;
        layout_measure(ui->layout, ui->count);
    }
    arrange_once(ui);
}

enum { LEAST_FIT_PX = 12 }; /* the smallest that is easy to read */

static int least_px(int px) {
    return px < LEAST_FIT_PX ? px : LEAST_FIT_PX;
}

/* Once the labels have their widths, the text size of those with sw_s.text.fit.
 * Their height is that of the full size, so this doesn't move anything. */
static void fit_text(sw_ui *ui) {
    for (int id = 1; id < ui->count; id++) {
        struct node *n = &ui->nodes[id];
        if (!n->fit)
            continue;
        const char *text = text_at(ui, n->text_at);
        /* As in paint_truncated, a pixel may be lost to rounding. */
        float room = (float)(label_room(ui, id) + (n->bold ? 1 : 0));
        int px = n->full_px, least = least_px(px);
        while (px > least &&
               scaled(ui, text_width(ui, text, px, n->bold)) > room + 1)
            px--;
        n->text_px = (unsigned char)px;
    }
}

void sw_label_with(sw_ui *ui, const char *text, const sw_style *styles,
                   int count) {
    check_frame(ui, "sw_label");
    long at = copy_text(ui, text, "sw_label");
    int id = add_node(ui, K_LABEL, "sw_label");
    apply_styles(ui, id, styles, count, "sw_label");

    struct node *n = &ui->nodes[id];
    struct layout_node *l = &ui->layout[id];
    float across = l->pad[LAYOUT_LEFT] + l->pad[LAYOUT_RIGHT];
    n->text_at = at;
    n->full_px = n->text_px;
    if (n->one_line) {
        /* As a browser has it, a line break is then a space. */
        for (char *c = ui->arena + at; *c; c++)
            *c = *c == '\n' ? ' ' : *c;
        n->full_w =
            across + text_width(ui, text_at(ui, at), n->text_px, n->bold);
        n->least_w = n->truncate ? across : n->full_w;
        if (n->fit)
            n->least_w +=
                text_width(ui, text_at(ui, at), least_px(n->text_px), n->bold);
        n->full_h = label_height(ui, id, 1);
    } else {
        int widest, lines = count_lines(ui, id, INT_MAX, &widest);
        n->full_w = across + to_logical(ui, widest);
        n->full_h = label_height(ui, id, lines);
        count_lines(ui, id, 0, &widest);
        n->least_w = across + to_logical(ui, widest);
    }
    set_natural(ui, id, n->full_w, n->full_h);
    l->baseline = l->pad[LAYOUT_TOP] + text_ascent(ui, n->text_px);
    l->min_w = n->least_w;
    l->shrinks = n->least_w < n->full_w;
    l->shrinks_first = n->truncate;
}

/* The padding of a field that its styles don't set, once they have been
 * applied. So that the first line of a sw_textarea is where a sw_input has it,
 * both have what is left of the usual height above and below the text. */
static void open_padding(sw_ui *ui, int id) {
    for (int side = 0; side < 4; side++)
        ui->layout[id].pad[side] = -1;
}

static void field_padding(sw_ui *ui, int id, unsigned char size) {
    float *pad = ui->layout[id].pad;
    float spare =
        (float)sizes[size].height - text_height(ui, ui->nodes[id].text_px);

    for (int side = 0; side < 4; side++) {
        if (pad[side] >= 0)
            continue;
        pad[side] = side == LAYOUT_LEFT || side == LAYOUT_RIGHT
                        ? (float)sizes[size].padding
                        : fmaxf(2, spare / 2);
    }
}

static void *remember(sw_ui *ui, uint64_t id, size_t size);

bool sw_input_at(const char *site, sw_ui *ui, char *text, size_t capacity,
                 const sw_style *styles, int count) {
    check_frame(ui, "sw_input");
    if (!text || !capacity || !memchr(text, 0, capacity))
        misuse("sw_input",
               "pass a terminated string and its capacity in bytes");
    int id = add_node(ui, K_INPUT, "sw_input");
    open_padding(ui, id);
    apply_styles(ui, id, styles, count, "sw_input");
    struct node *n = &ui->nodes[id];
    if (n->size > SIZE_LG)
        n->size = SIZE_MD;
    if (!n->text_px_set)
        n->text_px = (unsigned char)sizes[n->size].text_px;
    /* A height of its own, unless py says how much is around the text. */
    const float *pad = ui->layout[id].pad;
    bool tall = pad[LAYOUT_TOP] >= 0;
    field_padding(ui, id, n->size);
    set_natural(ui, id, 180,
                tall ? pad[LAYOUT_TOP] + text_height(ui, n->text_px) +
                           pad[LAYOUT_BOTTOM]
                     : (float)sizes[n->size].height);
    ui->layout[id].min_w = 0; /* long text scrolls inside it */
    ui->layout[id].baseline =
        (ui->layout[id].natural_h - text_height(ui, n->text_px)) / 2 +
        text_ascent(ui, n->text_px);
    n->site = n->id ? n->id : site;
    n->identity = identity(ui, n->site, K_INPUT);
    if (!n->hidden && n->autofocus && ui->autofocus == 0)
        ui->autofocus = id;
    ui->has_inputs = true;
    ui->last_field = id;
    if (n->hidden && ui->focus == n->identity)
        ui->focus = UI_NO_WIDGET;
    bool changed = ui_edit_buffer(ui, n->identity, text, capacity);
    n->text_at = copy_text(ui, text, "sw_input");
    if (!n->debounce)
        return changed;

    /* Field identity follows sw_key. The deadline disappears with the field,
     * even if the editor keeps its undo history for later. */
    int64_t *due = remember(ui, n->identity, sizeof *due);
    if (changed)
        *due = ui->frame_ms + n->debounce;
    if (!*due)
        return false;
    if (ui->submitted || !text[0] || *due <= ui->frame_ms) {
        *due = 0;
        ui->acted = true;
        return true;
    }
    if (!ui->debounce_at || *due < ui->debounce_at)
        ui->debounce_at = *due;
    return false;
}

bool sw_textarea_at(const char *site, sw_ui *ui, char *text, size_t capacity,
                    const sw_style *styles, int count) {
    const char *call = "sw_textarea";
    check_frame(ui, call);
    if (!text || !capacity || !memchr(text, 0, capacity))
        misuse(call, "pass a terminated string and its capacity in bytes");
    if (ui->depth == UI_MAX_DEPTH)
        misuse(call, "more than %d divs inside each other", UI_MAX_DEPTH);

    int outer = add_node(ui, K_DIV, call);
    ui->nodes[outer].field = true;
    ui->nodes[outer].tab = 8; /* as in CSS */
    open_padding(ui, outer);
    apply_styles(ui, outer, styles, count, call);
    struct node *n = &ui->nodes[outer];
    struct layout_node *l = &ui->layout[outer];
    /* Whatever the styles say, one child that fills it. */
    l->container = true;
    l->dir = LAYOUT_COL;
    l->columns = 0;
    l->items = LAYOUT_STRETCH;
    float pad[4];
    memcpy(pad, l->pad, sizeof pad); /* for the text, not the scrollbar */
    memset(l->pad, 0, sizeof l->pad);
    if (l->h_mode == LAYOUT_AUTO && !n->sized_by_text) {
        l->h_mode = LAYOUT_FIXED;
        l->h = 80;
    }
    if (n->size > SIZE_LG)
        n->size = SIZE_MD;
    if (!n->text_px_set)
        n->text_px = (unsigned char)sizes[n->size].text_px;
    if (!n->has_bg && n->variant != VARIANT_GHOST) {
        if (!n->has_text)
            n->content = ui->theme->colors[SW_BASE_CONTENT];
        n->bg = n->surface = ui->theme->colors[SW_BASE_200];
        n->has_bg = true;
    }
    n->overflow_y = true;
    n->site = n->id ? n->id : site;
    ui->scope[ui->depth] = identity(ui, n->site, K_DIV);
    n->identity = ui->scope[ui->depth];
    begin_view(ui, outer, n->identity);
    ui->keyed[ui->depth] = false;
    ui->stack[ui->depth++] = outer;

    int id = add_node(ui, K_INPUT, call);
    n = &ui->nodes[id];
    l = &ui->layout[id];
    n->many = true;
    n->one_line = ui->nodes[outer].one_line;
    n->tab = ui->nodes[outer].tab;
    n->indents = ui->nodes[outer].indents;
    n->marks = ui->mark_count;
    n->size = ui->nodes[outer].size;
    n->text_px = ui->nodes[outer].text_px;
    n->bold = ui->nodes[outer].bold;
    l->grow = 1; /* a click below the text counts too */
    memcpy(l->pad, pad, sizeof pad);
    field_padding(ui, id, n->size);
    n->identity = identity(ui, "", K_INPUT);
    ui->depth--;
    ui->draw_node = -1;
    if (!n->hidden && ui->nodes[outer].autofocus && ui->autofocus == 0)
        ui->autofocus = id;
    ui->has_inputs = true;
    ui->last_field = id;
    if (n->hidden && ui->focus == n->identity)
        ui->focus = UI_NO_WIDGET;
    bool changed = ui_edit_buffer(ui, n->identity, text, capacity);
    n->text_at = copy_text(ui, text, call);
    int widest, lines = count_lines(ui, id, INT_MAX, &widest);
    n->full_w =
        to_logical(ui, widest) + l->pad[LAYOUT_LEFT] + l->pad[LAYOUT_RIGHT];
    n->full_h = label_height(ui, id, lines);
    set_natural(ui, id, 180, n->full_h);
    l->baseline = l->pad[LAYOUT_TOP] + text_ascent(ui, n->text_px);
    l->min_w = 0;
    return changed;
}

bool sw_input_with(sw_ui *ui, char *text, size_t capacity,
                   const sw_style *styles, int count) {
    return sw_input_at("", ui, text, capacity, styles, count);
}

static const struct node *recent_field(sw_ui *ui, const char *call) {
    check_frame(ui, call);
    if (!ui->last_field)
        misuse(call, "call it after a sw_input or a sw_textarea");
    return &ui->nodes[ui->last_field];
}

sw_selection sw_input_selection(sw_ui *ui) {
    const struct node *n = recent_field(ui, "sw_input_selection");
    const struct editor *e = ui_editor(ui, n->identity);
    sw_selection s = { .focused = ui->focus == n->identity };
    if (e) {
        s.caret = e->cursor;
        s.start = e->cursor < e->anchor ? e->cursor : e->anchor;
        s.end = e->cursor < e->anchor ? e->anchor : e->cursor;
    }
    return s;
}

void sw_input_select(sw_ui *ui, size_t start, size_t end) {
    const struct node *n = recent_field(ui, "sw_input_select");
    ui_select(ui, n->identity, text_at(ui, n->text_at), start, end);
}

void sw_input_focus(sw_ui *ui) {
    const struct node *n = recent_field(ui, "sw_input_focus");
    if (ui->focus == n->identity)
        return;
    const struct editor *e = ui_editor(ui, n->identity);
    ui->editor = e ? *e : (struct editor){ .id = n->identity };
    ui->editor.moved = true;
    ui->focus = n->identity;
    ui->caret_hidden = false;
    ui->acted = true;
}

void sw_input_insert(sw_ui *ui, const char *text) {
    const char *call = "sw_input_insert";
    const struct node *n = recent_field(ui, call);
    if (!text)
        misuse(call, "text is NULL; pass a string, such as \"\"");
    char *clean = *text ? ui_clean_paste(text, n->many) : NULL;
    if (*text && !clean)
        return;
    sw_input_focus(ui);
    ui_edit(ui, (struct edit_event){
                    .op = EDIT_INSERT, .paste = clean, .typed = true });
    ui->acted = true; /* the field takes it when it is drawn again */
}

void sw_input_backspace(sw_ui *ui) {
    recent_field(ui, "sw_input_backspace");
    sw_input_focus(ui);
    ui_edit(ui, (struct edit_event){ .op = EDIT_BACKSPACE });
    ui->acted = true;
}

void sw_highlight(sw_ui *ui, size_t from, size_t to, sw_color color) {
    const char *call = "sw_highlight";
    recent_field(ui, call);
    struct node *n = &ui->nodes[ui->last_field];
    if (!n->many)
        misuse(call, "it colours a sw_textarea, not a sw_input");
    if (n->mark_count && from < ui->marks[ui->mark_count - 1].to)
        misuse(call,
               "%zu is before the end of the last one, %zu; go through the "
               "text in order",
               from, ui->marks[ui->mark_count - 1].to);
    if (from >= to)
        return;
    reserve((void **)&ui->marks, &ui->mark_capacity, ui->mark_count + 1,
            sizeof *ui->marks);
    ui->marks[ui->mark_count++] = (struct mark){
        .from = from, .to = to, .argb = theme_color(ui, (float)color, call)
    };
    n->mark_count++;
}

static bool same_word(const char *a, const char *b, size_t len) {
    for (size_t i = 0; i < len; i++) {
        char c = b[i] >= 'A' && b[i] <= 'Z' ? (char)(b[i] + 32) : b[i];
        if (a[i] != c)
            return false;
    }
    return !a[len];
}

static bool key_exists(const char *name, size_t len) {
    static const char *const names[] = { "enter",   "escape",    "space",
                                         "tab",     "backspace", "delete",
                                         "insert",  "home",      "end",
                                         "page_up", "page_down", "up",
                                         "down",    "left",      "right" };
    if (len == 0)
        return false;
    if (len == 1)
        return *name > 32 && *name < 127;
    if ((*name == 'f' || *name == 'F') && len <= 3 && name[1] >= '1' &&
        name[1] <= '9' && (len == 2 || (name[2] >= '0' && name[2] <= '9')))
        return true;
    for (size_t i = 0; i < sizeof names / sizeof *names; i++)
        if (same_word(names[i], name, len))
            return true;
    return false;
}

/* Shift is needed to type a ?, so it says nothing more. */
static unsigned key_mods(unsigned mods, const char *name, size_t len) {
    bool letter =
        (*name >= 'a' && *name <= 'z') || (*name >= 'A' && *name <= 'Z');
    return len == 1 && !letter ? mods & ~(unsigned)UI_SHIFT : mods;
}

void ui_key(sw_ui *ui, unsigned mods, const char *name) {
    size_t len = strlen(name);
    int most = (int)(sizeof ui->keys / sizeof *ui->keys);
    if (!ui->wants_keys || ui->key_count == most ||
        len >= sizeof ui->keys->name || !key_exists(name, len))
        return;
    struct key *key = &ui->keys[ui->key_count++];
    key->mods = key_mods(mods, name, len);
    for (size_t i = 0; i <= len; i++)
        key->name[i] =
            name[i] >= 'A' && name[i] <= 'Z' ? (char)(name[i] + 32) : name[i];
}

const char *ui_read_key(const char *name, unsigned *mods) {
    *mods = 0;
    for (;;) {
        size_t len = strcspn(name, "+");
        if (!len || !name[len]) /* the last one, or a + itself */
            break;
        if (same_word("ctrl", name, len))
            *mods |= UI_CTRL;
        else if (same_word("shift", name, len))
            *mods |= UI_SHIFT;
        else if (same_word("alt", name, len))
            *mods |= UI_ALT;
        else
            break;
        name += len + 1;
    }
    return key_exists(name, strlen(name)) ? name : NULL;
}

bool sw_shortcut(sw_ui *ui, const char *keys) {
    const char *call = "sw_shortcut";
    check_frame(ui, call);
    ui->wants_keys = true;
    unsigned mods;
    const char *name = ui_read_key(keys ? keys : "", &mods);
    if (!name)
        misuse(call,
               "no key is called \"%s\"; write it like \"ctrl+s\", \"f5\" or "
               "\"page_up\"",
               keys ? keys : "NULL");
    size_t len = strlen(name);
    mods = key_mods(mods, name, len);
    for (int i = 0; i < ui->key_count; i++) {
        if (ui->keys[i].mods == mods &&
            same_word(ui->keys[i].name, name, len)) {
            ui->acted = true;
            return true;
        }
    }
    return false;
}

bool sw_copy(sw_ui *ui, const char *text) {
    check_frame(ui, "sw_copy");
    return text && ui->copy_selection && ui->input_serial &&
           ui->copy_selection(ui->clipboard, ui->input_serial, text,
                              strlen(text));
}

bool ui_hold(sw_ui *ui, unsigned code, const char *name) {
    int most = (int)(sizeof ui->held / sizeof *ui->held), kept = 0;
    int before = ui->held_count;

    /* Let go of it first, so that no key is there twice. */
    for (int i = 0; code && i < before; i++)
        if (ui->held[i].code != code)
            ui->held[kept++] = ui->held[i];
    ui->held_count = kept;
    size_t len = name ? strlen(name) : 0;
    if (len && kept < most && len < sizeof ui->held->name &&
        key_exists(name, len)) {
        struct held_key *key = &ui->held[ui->held_count++];
        key->code = code;
        for (size_t i = 0; i <= len; i++)
            key->name[i] = name[i] >= 'A' && name[i] <= 'Z'
                               ? (char)(name[i] + 32)
                               : name[i];
    }
    bool changed = kept != before || ui->held_count != kept;
    ui->held_news |= changed;
    return changed;
}

bool sw_key_held(sw_ui *ui, const char *key) {
    const char *call = "sw_key_held";
    check_frame(ui, call);
    size_t len = key ? strlen(key) : 0;
    if (!key_exists(key, len))
        misuse(call,
               "no key is called \"%s\"; pass one, such as \"w\", \"left\" or "
               "\"space\"",
               key ? key : "NULL");
    ui->wants_keys = ui->wants_held = true;
    /* The app may move something that this frame has already drawn. */
    if (ui->held_news)
        ui->acted = true;
    for (int i = 0; !ui->focus && i < ui->held_count; i++)
        if (same_word(ui->held[i].name, key, len))
            return true;
    return false;
}

bool sw_input_submitted(sw_ui *ui) {
    check_frame(ui, "sw_input_submitted");
    return ui->submitted;
}

static int iround(float v) {
    return v >= 0 ? (int)(v + 0.5f) : -(int)(-v + 0.5f);
}

static uint64_t hit_id(const sw_ui *ui, int at) {
    return ui->last_hits[at].id;
}

static uint64_t size_id(const sw_ui *ui, int at) {
    return ui->sizes[at].id;
}

/* Stable lists need one comparison per entry. Bound the extra work for
 * reordered or replaced lists by indexing after one list's worth of misses.
 * Identities are already hashed. Slots hold array offsets plus one. */
static int previous(const sw_ui *ui, struct lookup *l, int count,
                    uint64_t (*id_at)(const sw_ui *, int), uint64_t id) {
    if (!count)
        return -1;
    int at = l->next;
    for (int i = 0; i < count; i++) {
        if (id_at(ui, at) == id) {
            l->next = at + 1 == count ? 0 : at + 1;
            return at;
        }
        if (count >= 32 && (l->mask || ++l->scanned >= count))
            break;
        if (++at == count)
            at = 0;
    }
    if (count < 32 || l->scanned < count)
        return -1;
    if (!l->mask) {
        int size = 64;
        while (size / 2 < count)
            size *= 2;
        reserve((void **)&l->slots, &l->capacity, size, sizeof *l->slots);
        memset(l->slots, 0, (size_t)size * sizeof *l->slots);
        l->mask = size - 1;
        for (int i = 0; i < count; i++) {
            int slot = (int)(id_at(ui, i) & (unsigned)l->mask);
            while (l->slots[slot])
                slot = (slot + 1) & l->mask;
            l->slots[slot] = i + 1;
        }
    }
    int slot = (int)(id & (unsigned)l->mask);
    while (l->slots[slot]) {
        at = l->slots[slot] - 1;
        if (id_at(ui, at) == id) {
            l->next = at + 1 == count ? 0 : at + 1;
            return at;
        }
        slot = (slot + 1) & l->mask;
    }
    return -1;
}

static const struct hit *last_hit(sw_ui *ui, uint64_t id) {
    int at = previous(ui, &ui->hit_lookup, ui->last_hit_count, hit_id, id);
    return at < 0 ? NULL : &ui->last_hits[at];
}

static bool side_down(const sw_ui *ui, int button, uint64_t id) {
    return ui->side_pressed[button] == id || ui->side_let_go[button] == id;
}

/* Fill in what sw_s.pointer asked for. This frame isn't laid out yet, so
 * positions come from the last one. */
static void tell_pointer(sw_ui *ui, int id) {
    struct node *n = &ui->nodes[id];

    if (!n->pointer_count)
        return;
    if (n->asks_all)
        ui->wants_mods = true;
#ifdef SWAN_BACKDROP
    if (ui->input_blocked)
        return;
#endif
    const struct hit *hit = last_hit(ui, n->identity);
    if (!hit)
        return; /* new this frame */
    sw_pointer p = {
        .over = hit->over && !n->disabled,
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
        int button = p.down ? UI_LEFT : p.right_down ? UI_RIGHT : UI_MIDDLE;
        const struct pointer_drag *drag = &ui->drag[button];
        p.dragged = drag->dragged;
        p.dx = drag->dx;
        p.dy = drag->dy;
    }
    if (ui->wheel_on == hit->id) {
        p.wheel_x = ui->wheel_x;
        p.wheel_y = ui->wheel_y;
    }
    bool acted = p.clicked || p.right_clicked || p.middle_clicked ||
                 p.wheel_x != 0 || p.wheel_y != 0;
    n->told = p.over || p.down || p.right_down || p.middle_down || acted;
    if (n->told) {
        unsigned mods = acted && ui->clicked_mods ? ui->click_mods : ui->mods;
        p.shift = mods & UI_SHIFT;
        p.ctrl = mods & UI_CTRL;
        p.alt = mods & UI_ALT;
    }
    for (int i = 0; i < n->pointer_count; i++) {
        *n->pointers[i] = p;
    }
    /* What the app does about it may show in what this frame has already
     * drawn, so draw once more. The next frame has nothing new to tell. */
    bool news = n->asks_all ? n->told || hit->told
                            : p.down || p.clicked; /* not a mere hover */
    if (ui->stirred && news)
        ui->acted = true;
}

void sw_custom_with(sw_ui *ui, const sw_drawing *drawing,
                    const sw_style *styles, int count) {
    check_frame(ui, "sw_custom");
    if (!drawing || !drawing->paint || drawing->width < 0 ||
        drawing->height < 0 || (drawing->bytes && !drawing->data)) {
        misuse("sw_custom", "pass a paint callback, nonnegative sizes and data "
                            "for nonzero bytes");
    }
    int id = add_node(ui, K_CUSTOM, "sw_custom");
    apply_styles(ui, id, styles, count, "sw_custom");
    struct node *n = &ui->nodes[id];
    n->paint = drawing->paint;
    n->bytes = drawing->bytes;
    if (n->bytes) {
        n->data_at = arena_push(ui, drawing->data, n->bytes);
    }
    /* No natural size in a direction: stretch there, as a div does. */
    struct layout_node *l = &ui->layout[id];
    bool auto_w = l->w_mode == LAYOUT_AUTO && !drawing->width;
    bool auto_h = l->h_mode == LAYOUT_AUTO && !drawing->height;
    set_natural_fixed(ui, id, (float)drawing->width, (float)drawing->height);
    if (auto_w)
        l->w_mode = LAYOUT_AUTO;
    if (auto_h)
        l->h_mode = LAYOUT_AUTO;
    /* paint is given the size it gets, so it never spills. */
    l->min_w = l->min_h = 0;
}

/* Pictures, for img.c. */

int sw__add_image(sw_ui *ui, const struct image_node *image,
                  const sw_style *styles, int count) {
    check_frame(ui, "sw_img");
    int id = add_node(ui, K_CUSTOM, "sw_img");
    apply_styles(ui, id, styles, count, "sw_img");
    struct node *n = &ui->nodes[id];
    if (!n->identity)
        n->identity = identity(ui, "sw_img", K_CUSTOM);
    n->paint = image->paint;
    n->bytes = image->bytes;
    n->data_at = arena_push(ui, image->data, image->bytes);
    n->fills = true;
    return id;
}

/* How the width of an image is decided, or its height. */
enum image_side {
    IMAGE_OPEN,  /* by the picture */
    IMAGE_GIVEN, /* by a style, in pixels */
    IMAGE_FROM_LAYOUT,
};

static enum image_side image_side(sw_ui *ui, int id, bool across) {
    struct layout_node *l = &ui->layout[id];
    const struct layout_node *p = &ui->layout[l->parent];
    unsigned char *mode = across ? &l->w_mode : &l->h_mode;
    unsigned both = across ? 1 << LAYOUT_LEFT | 1 << LAYOUT_RIGHT
                           : 1 << LAYOUT_TOP | 1 << LAYOUT_BOTTOM;

    if (p->columns && across && *mode == LAYOUT_AUTO && !l->absolute)
        *mode = LAYOUT_FULL; /* the cell */
    if (l->absolute && *mode == LAYOUT_AUTO && (l->pin & both) == both)
        return IMAGE_FROM_LAYOUT;
    if (!l->absolute && !p->columns && l->grow > 0) {
        if ((p->dir == LAYOUT_ROW) == across)
            return IMAGE_FROM_LAYOUT;
        /* One that fills a stack is as wide as the stack too. */
        if (across && *mode == LAYOUT_AUTO && p->items == LAYOUT_STRETCH)
            return IMAGE_FROM_LAYOUT;
    }
    if (*mode == LAYOUT_FIXED)
        return IMAGE_GIVEN;
    return *mode == LAYOUT_FULL ? IMAGE_FROM_LAYOUT : IMAGE_OPEN;
}

bool sw__image_is_sized(sw_ui *ui, int id) {
    return image_side(ui, id, true) != IMAGE_OPEN &&
           image_side(ui, id, false) != IMAGE_OPEN;
}

/* w and h are the picture's. What the layout decides is as it was in the last
 * frame, and as with sw_space, swan draws again if that has changed. */
void sw__size_image(sw_ui *ui, int id, float w, float h) {
    struct layout_node *l = &ui->layout[id];
    struct node *n = &ui->nodes[id];
    enum image_side across = image_side(ui, id, true);
    enum image_side down = image_side(ui, id, false);
    float shape = h / w;

    if (across == IMAGE_FROM_LAYOUT || down == IMAGE_FROM_LAYOUT) {
        int at = previous(ui, &ui->size_lookup, ui->size_count, size_id,
                          n->identity);
        n->sized = true;
        n->told_w = at >= 0 ? ui->sizes[at].w : 0;
        n->told_h = at >= 0 ? ui->sizes[at].h : 0;
    }
    if (across == IMAGE_OPEN && down == IMAGE_OPEN) {
        /* As it is, but no wider than its room: max-w-full. */
        int room = l->absolute ? 0 : sw_div_rect(ui).w;
        l = &ui->layout[id];
        if (room > 0)
            w = fminf(w, (float)room);
        w = layout_limit_w(l, w);
        h = w * shape;
        if (layout_limit_h(l, h) < h) {
            h = layout_limit_h(l, h);
            w = h / shape;
        }
    } else if (down == IMAGE_OPEN) {
        if (across == IMAGE_GIVEN)
            w = layout_limit_w(l, l->w);
        else if (n->told_w > 0)
            w = (float)n->told_w;
        h = w * shape;
    } else if (across == IMAGE_OPEN) {
        if (down == IMAGE_GIVEN)
            h = layout_limit_h(l, l->h);
        else if (n->told_h > 0)
            h = (float)n->told_h;
        w = h / shape;
    }
    l->natural_w = across == IMAGE_FROM_LAYOUT && l->grow > 0 ? 0 : w;
    l->natural_h = down == IMAGE_FROM_LAYOUT && l->grow > 0 ? 0 : h;
    if (across == IMAGE_OPEN) {
        l->w_mode = LAYOUT_FIXED;
        l->w = w;
    }
    if (down == IMAGE_OPEN) {
        l->h_mode = LAYOUT_FIXED;
        l->h = h;
    }
    l->shrinks = true;
}

/* Building blocks. */

sw_rect sw_space_at(const char *site, sw_ui *ui, int w, int h,
                    const sw_style *styles, int count) {
    check_frame(ui, "sw_space");
    if (w < 0 || h < 0) {
        misuse("sw_space", "size %d x %d is negative; pass 0 or more", w, h);
    }
    int id = add_node(ui, K_SPACE, "sw_space");
    apply_styles(ui, id, styles, count, "sw_space");
    struct node *n = &ui->nodes[id];
    struct layout_node *l = &ui->layout[id];
    n->site = n->id ? n->id : site;
    n->identity = identity(ui, n->site, K_SPACE);
    if (!n->disabled)
        tell_pointer(ui, id);
    show_hover(ui, id);
    ui->draw_node = id;
    ui->draw_depth = ui->depth;

    bool sized = l->w_mode != LAYOUT_AUTO || l->h_mode != LAYOUT_AUTO ||
                 l->grow > 0 || n->w_auto || n->h_auto ||
                 layout_limit_w(l, (float)w) != (float)w ||
                 layout_limit_h(l, (float)h) != (float)h;
    set_natural(ui, id, (float)w, (float)h);
    if (l->w_mode == LAYOUT_AUTO && !n->w_auto) {
        l->w_mode = LAYOUT_FIXED;
        l->w = (float)w;
    }
    if (l->h_mode == LAYOUT_AUTO && !n->h_auto) {
        l->h_mode = LAYOUT_FIXED;
        l->h = (float)h;
    }
    if (!sized)
        return (sw_rect){ 0, 0, w, h };
    /* The app draws at the size it gets, so it may be less than w and h. */
    if (!n->w_auto)
        l->min_w = 0;
    if (!n->h_auto)
        l->min_h = 0;

    /* Until it has been laid out, the best guess. */
    n->sized = true;
    n->told_w =
        iround(layout_limit_w(l, l->w_mode == LAYOUT_FIXED ? l->w : (float)w));
    n->told_h =
        iround(layout_limit_h(l, l->h_mode == LAYOUT_FIXED ? l->h : (float)h));
    int at =
        previous(ui, &ui->size_lookup, ui->size_count, size_id, n->identity);
    if (at >= 0) {
        n->told_w = ui->sizes[at].w;
        n->told_h = ui->sizes[at].h;
    }
    return (sw_rect){ 0, 0, n->told_w, n->told_h };
}

uint32_t sw_argb(sw_ui *ui, sw_color color) {
    check_frame(ui, "sw_argb");
    return theme_color(ui, (float)color, "sw_argb");
}

/* Themes. A switch waits for the next frame, so one frame never mixes two
 * themes' colours. */

bool sw_set_theme(sw_ui *ui, const char *name) {
    check_frame(ui, "sw_set_theme");
    const sw_theme *theme = name ? theme_find(name) : NULL;
    if (!theme) {
        return false;
    }
    sw_set_custom_theme(ui, theme);
    return true;
}

void sw_set_custom_theme(sw_ui *ui, const sw_theme *theme) {
    check_frame(ui, "sw_set_custom_theme");
    if (!theme)
        misuse("sw_set_custom_theme", "theme is NULL");
    if (theme != ui->theme) {
        ui->next_theme = theme;
        ui->acted = true; /* draw again, in the new theme */
    }
}

const sw_theme *sw_theme_find(const char *name) {
    return name ? theme_find(name) : NULL;
}

const char *sw_theme_name(sw_ui *ui) {
    check_frame(ui, "sw_theme_name");
    const sw_theme *theme = ui->next_theme ? ui->next_theme : ui->theme;
    return theme->name ? theme->name : "custom";
}

const char *sw_theme_at(int index) {
    const sw_theme *theme = theme_at(index);
    return theme ? theme->name : NULL;
}

/* Switch step themes along the list, wrapping at both ends. */
static const char *theme_step(sw_ui *ui, int step) {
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

const char *sw_next_theme(sw_ui *ui) {
    check_frame(ui, "sw_next_theme");
    return theme_step(ui, 1);
}

const char *sw_prev_theme(sw_ui *ui) {
    check_frame(ui, "sw_prev_theme");
    return theme_step(ui, -1);
}

#ifdef SWAN_BACKDROP
void sw_release_surfaces(sw_ui *ui) {
    /* The next module is a new app, so its time starts at 0. */
    ui->shared->clock_started = false;
    ui->time = 0;
    if (ui->update_surfaces)
        ui->update_surfaces(ui, true);
}

void sw_backdrop(sw_ui *ui, void (*draw)(sw_ui *, void *), void *state) {
    check_frame(ui, "sw_backdrop");
    ui->input_blocked = true;
    ui->pressed = ui->released = ui->focus = UI_NO_WIDGET;
    ui->drag_view = 0;
    ui->autofocus = -1;
    clear_events(ui, ui->event_count);
    draw(ui, state);
    ui->draw_node = -1;
}
#endif

static int draw_node(const sw_ui *ui) {
    return ui->draw_node >= 0 ? ui->draw_node : ui->stack[ui->depth - 1];
}

void sw_fill(sw_ui *ui, sw_rect r, int radius, sw_color color) {
    check_frame(ui, "sw_fill");
    sw_fill_argb(ui, r, radius, theme_color(ui, (float)color, "sw_fill"));
}

void sw_fill_argb(sw_ui *ui, sw_rect r, int radius, uint32_t argb) {
    check_frame(ui, "sw_fill");
    if (radius < 0) {
        misuse("sw_fill", "radius is %d; pass 0 for square corners", radius);
    }
    add_paint(ui, (struct paint){ .type = P_FILL,
                                  .node = draw_node(ui),
                                  .r = r,
                                  .radius = radius,
                                  .argb = argb });
}

void sw_clip_begin(sw_ui *ui, sw_rect r, int radius) {
    check_frame(ui, "sw_clip_begin");
    if (ui->clip_open) {
        misuse("sw_clip_begin", "clips don't nest; call sw_clip_end first");
    }
    if (radius < 0) {
        misuse("sw_clip_begin", "radius is %d; pass 0 for square corners",
               radius);
    }
    ui->clip_open = true;
    add_paint(ui, (struct paint){ .type = P_CLIP_BEGIN,
                                  .node = draw_node(ui),
                                  .r = r,
                                  .radius = radius });
}

void sw_clip_end(sw_ui *ui) {
    check_frame(ui, "sw_clip_end");
    if (!ui->clip_open) {
        misuse("sw_clip_end", "no clip is active; call sw_clip_begin first");
    }
    ui->clip_open = false;
    add_paint(ui, (struct paint){ .type = P_CLIP_END });
}

void sw_text(sw_ui *ui, int x, int y, const char *text, sw_color color) {
    check_frame(ui, "sw_text");
    sw_text_argb(ui, x, y, text, theme_color(ui, (float)color, "sw_text"));
}

void sw_text_argb(sw_ui *ui, int x, int y, const char *text, uint32_t argb) {
    check_frame(ui, "sw_text");
    long at = copy_text(ui, text, "sw_text");
    add_paint(ui, (struct paint){ .type = P_TEXT,
                                  .node = draw_node(ui),
                                  .r = { x, y, 0, 0 },
                                  .argb = argb,
                                  .text_at = at });
}

float sw_time(sw_ui *ui) {
    return ui->time;
}

sw_rect sw_window_rect(sw_ui *ui) {
    check_frame(ui, "sw_window_rect");
    return (sw_rect){ 0, 0, ui->width, ui->height };
}

/* The room for the children of a div. */
static void inner_size(const sw_ui *ui, int id, int *w, int *h) {
    const struct layout_node *l = &ui->layout[id];
    float across = l->scroll ? view_width(l) : l->width;

    *w = iround(fmaxf(0, across - l->pad[LAYOUT_LEFT] - l->pad[LAYOUT_RIGHT]));
    *h = iround(
        fmaxf(0, l->height - l->pad[LAYOUT_TOP] - l->pad[LAYOUT_BOTTOM]));
}

sw_rect sw_div_rect(sw_ui *ui) {
    check_frame(ui, "sw_div_rect");
    int id = ui->stack[ui->depth - 1];
    struct node *n = &ui->nodes[id];

    if (!id) {
        struct layout_node *l = &ui->layout[id];
        int w, h;
        l->width = (float)ui->width;
        l->height = (float)ui->height;
        inner_size(ui, id, &w, &h);
        return (sw_rect){ 0, 0, w, h };
    }
    if (!n->asked) {
        int at = previous(ui, &ui->size_lookup, ui->size_count, size_id,
                          n->identity);
        n->asked = true;
        n->told_w = at >= 0 ? ui->sizes[at].w : 0;
        n->told_h = at >= 0 ? ui->sizes[at].h : 0;
    }
    return (sw_rect){ 0, 0, n->told_w, n->told_h };
}

bool sw_xs(sw_ui *ui) {
    check_frame(ui, "sw_xs");
    return ui->width >= 480;
}

bool sw_sm(sw_ui *ui) {
    check_frame(ui, "sw_sm");
    return ui->width >= 640;
}

bool sw_md(sw_ui *ui) {
    check_frame(ui, "sw_md");
    return ui->width >= 768;
}

bool sw_lg(sw_ui *ui) {
    check_frame(ui, "sw_lg");
    return ui->width >= 1024;
}

/* A side that was sized to fit the content doesn't count, or a small popup
 * would switch itself to its tiny version. Width is 0 while measuring. */
static bool too_small(int size, int fitted, int least) {
    return size && size < least && size != fitted;
}

bool sw_tiny(sw_ui *ui) {
    check_frame(ui, "sw_tiny");
    return too_small(ui->width, ui->fitted_width, TINY_WIDTH) ||
           too_small(ui->height, ui->fitted_height, TINY_HEIGHT);
}

void sw_text_in_with(sw_ui *ui, sw_rect r, const char *text,
                     const uint32_t *argb, const sw_style *styles, int count) {
    check_frame(ui, "sw_text_in");
    long at = copy_text(ui, text, "sw_text_in");
    sw_look look = sw_look_of(ui, sw__array(styles, count));
    int node = draw_node(ui);
    int px = look.text_px ? look.text_px : TEXT_PX;
    /* The first text in a control is what it lines up by. */
    if (ui->nodes[node].kind == K_SPACE && ui->layout[node].baseline < 0)
        ui->layout[node].baseline = (float)r.y +
                                    ((float)r.h - text_height(ui, px)) / 2 +
                                    text_ascent(ui, px);
    add_paint(ui,
              (struct paint){ .type = P_TEXT_IN,
                              .node = node,
                              .r = r,
                              .argb = argb            ? *argb
                                      : look.has_text ? look.text
                                                      : ui->nodes[node].content,
                              .text_at = at,
                              .px = (unsigned char)px,
                              .align = look.centre  ? ALIGN_CENTER
                                       : look.right ? ALIGN_RIGHT
                                                    : ALIGN_LEFT,
                              .bold = look.bold });
}

sw_rect sw_text_size_with(sw_ui *ui, const char *text, const sw_style *styles,
                          int count) {
    check_frame(ui, "sw_text_size");
    if (!text) {
        misuse("sw_text_size", "text is NULL; pass a string, such as \"\"");
    }
    sw_look look = sw_look_of(ui, sw__array(styles, count));
    int px = look.text_px ? look.text_px : TEXT_PX;
    return (sw_rect){ 0, 0, (int)ceilf(text_width(ui, text, px, look.bold)),
                      (int)ceilf(text_height(ui, px)) };
}

void sw_border_argb(sw_ui *ui, sw_rect r, int radius, uint32_t line,
                    uint32_t fill) {
    check_frame(ui, "sw_border_argb");
    if (radius < 0) {
        misuse("sw_border_argb", "radius is %d; pass 0 for square corners",
               radius);
    }
    add_paint(ui, (struct paint){ .type = P_BORDER,
                                  .node = draw_node(ui),
                                  .r = r,
                                  .radius = radius,
                                  .argb = fill,
                                  .line = line });
}

void sw_line(sw_ui *ui, float x1, float y1, float x2, float y2, float width,
             sw_color color) {
    check_frame(ui, "sw_line");
    sw_line_argb(ui, x1, y1, x2, y2, width,
                 theme_color(ui, (float)color, "sw_line"));
}

void sw_line_argb(sw_ui *ui, float x1, float y1, float x2, float y2,
                  float width, uint32_t argb) {
    check_frame(ui, "sw_line");
    float sum = x1 + y1 + x2 + y2;
    if (!(width > 0) || !isfinite(width) || !isfinite(sum))
        misuse("sw_line", "the width must be above 0, and all of it finite");
    /* What it covers, in whole pixels. */
    int left = (int)floorf(fminf(x1, x2) - width / 2);
    int top = (int)floorf(fminf(y1, y2) - width / 2);
    int right = (int)ceilf(fmaxf(x1, x2) + width / 2);
    int bottom = (int)ceilf(fmaxf(y1, y2) + width / 2);
    add_paint(ui,
              (struct paint){ .type = P_LINE,
                              .node = draw_node(ui),
                              .r = { left, top, right - left, bottom - top },
                              .at = { x1, y1, x2, y2 },
                              .thickness = width,
                              .argb = argb });
}

void sw_arc(sw_ui *ui, sw_rect r, float width, float from, float to,
            sw_color color) {
    check_frame(ui, "sw_arc");
    sw_arc_argb(ui, r, width, from, to,
                theme_color(ui, (float)color, "sw_arc"));
}

void sw_arc_argb(sw_ui *ui, sw_rect r, float width, float from, float to,
                 uint32_t argb) {
    check_frame(ui, "sw_arc");
    if (!(width > 0) || !isfinite(width) || !isfinite(from) || !isfinite(to))
        misuse("sw_arc", "the width must be above 0, and all of it finite");
    add_paint(ui, (struct paint){ .type = P_ARC,
                                  .node = draw_node(ui),
                                  .r = r,
                                  .at = { from, to },
                                  .thickness = width,
                                  .argb = argb });
}

void sw_path(sw_ui *ui, sw_rect r, const char *path, float grid, float width,
             sw_color color) {
    check_frame(ui, "sw_path");
    sw_path_argb(ui, r, path, grid, width,
                 theme_color(ui, (float)color, "sw_path"));
}

void sw_path_argb(sw_ui *ui, sw_rect r, const char *path, float grid,
                  float width, uint32_t argb) {
    check_frame(ui, "sw_path");
    if (!(width > 0) || !isfinite(width) || !(grid > 0) || !isfinite(grid))
        misuse("sw_path", "the grid and the width must be above 0, and finite");
    long at = copy_text(ui, path, "sw_path");
    add_paint(ui, (struct paint){ .type = P_PATH,
                                  .node = draw_node(ui),
                                  .r = r,
                                  .at = { grid },
                                  .thickness = width,
                                  .draw_path = path_draw,
                                  .argb = argb,
                                  .text_at = at });
}

uint32_t sw_mix(uint32_t a, uint32_t b, float amount) {
    amount = amount > 0 ? fminf(amount, 1) : 0;
    return mix(a, b, (unsigned)iround(256 * amount));
}

static void look_at(sw_ui *ui, sw_look *look, sw_style s) {
    const char *call = "sw_look_of";

    switch (s.kind) {
    case SW__BUNDLE:
        if (!s.list || s.list[0].kind != SW__BUNDLE_START)
            misuse(call,
                   "an SW_STYLE is gone; it lasts until the end of the block "
                   "it was written in, so don't return one from a function");
        for (int i = 1; i <= s.count; i++)
            look_at(ui, look, s.list[i]);
        break;
    case SW__ARRAY:
        if (s.count && !s.list)
            misuse(call, "styles are missing; pass styles from sw_s");
        for (int i = 0; i < s.count; i++)
            look_at(ui, look, s.list[i]);
        break;
    case SW__INTENT:
    case SW__BG:
        look->has_bg = s.value != -1;
        look->bg = look->bg_content = 0;
        if (look->has_bg) {
            look->bg = theme_color(ui, s.value, call);
            look->bg_content =
                ui->theme->colors[content_of((sw_color)(int)s.value)];
        }
        break;
    case SW__TEXT:
        look->has_text = true;
        look->text = theme_color(ui, s.value, call);
        break;
    case SW__ROUNDED:
        look->radius = iround(style_number(s, call, "sw_s.rounded"));
        break;
    case SW__TEXT_SIZE:
        if (!(s.value >= 1 && s.value <= 255))
            misuse(call, "text size is %g; pass 1 to 255 px", (double)s.value);
        look->text_px = (int)s.value;
        break;
    case SW__SIZE:
        look->sm = s.value == SIZE_SM;
        look->lg = s.value == SIZE_LG;
        break;
    case SW__VARIANT:
        look->outline = s.value == 1;
        look->ghost = s.value == 2;
        break;
    case SW__TEXT_ALIGN:
        look->left = s.value == ALIGN_LEFT;
        look->centre = s.value == ALIGN_CENTER;
        look->right = s.value == ALIGN_RIGHT;
        break;
    case SW__ICON:
        look->icon = s.id;
        break;
    case SW__BOLD:
        look->bold = true;
        break;
    case SW__DISABLED:
        look->disabled = s.value != 0;
        break;
    }
}

sw_look sw_look_of(sw_ui *ui, sw_style style) {
    check_frame(ui, "sw_look_of");
    const struct node *parent = &ui->nodes[ui->stack[ui->depth - 1]];
    sw_look look = {
        .surface = parent->surface,
        .content = parent->content,
        .radius = -1,
        .theme_radius = ui->theme->radius,
    };
    look_at(ui, &look, style);
    return look;
}

void sw_space_end(sw_ui *ui) {
    check_frame(ui, "sw_space_end");
    ui->draw_node = -1;
}

void *sw_state_bytes(sw_ui *ui, const char *site, const char *type,
                     size_t size) {
    check_frame(ui, "sw_state");
    /* The sw_space just before it, unless a sw_key has begun since. */
    bool space = ui->draw_node >= 0 && ui->depth <= ui->draw_depth;
    uint64_t hash =
        space ? ui->nodes[ui->draw_node].identity : ui->scope[ui->depth - 1];
    /* Mixed with the size first, which no widget's is. So the two are counted
     * apart, and state can come and go without a widget becoming another. */
    hash = mix_text(mix_id(hash ^ mix_id(size)), type);
    uint64_t id = next_identity(ui, mix_id(mix_text(hash, site)), false);

    return remember(ui, id, size);
}

static void *remember(sw_ui *ui, uint64_t id, size_t size) {
    /* In the same order as last frame, as in last_hit. */
    for (int i = 0, at = ui->next_memory; i < ui->memory_count; i++, at++) {
        if (at >= ui->memory_count)
            at = 0;
        if (ui->memory[at].id == id) {
            ui->next_memory = at + 1;
            ui->memory[at].used = true;
            return ui->memory[at].bytes;
        }
    }
    void *bytes = calloc(1, size);
    if (!bytes)
        misuse("sw_state", "out of memory");
    reserve((void **)&ui->memory, &ui->memory_capacity, ui->memory_count + 1,
            sizeof *ui->memory);
    ui->memory[ui->memory_count++] =
        (struct memory){ .id = id, .bytes = bytes, .used = true };
    return bytes;
}

static void release_memory(sw_ui *ui, void *bytes) {
    if (ui->tasks)
        ui->forget_task(ui, bytes);
    free(bytes);
}

#ifdef SWAN_BACKDROP
sw_io *sw_io_bind(sw_ui *ui, sw_io *io) {
    sw_io *old = ui->app_io;
    ui->app_io = io;
    return old;
}
#endif

/* Let go of the state that nothing asked for in this frame. */
static void forget(sw_ui *ui) {
    int kept = 0;

    for (int i = 0; i < ui->memory_count; i++) {
        struct memory m = ui->memory[i];
        if (m.used) {
            m.used = false;
            ui->memory[kept++] = m;
        } else {
            release_memory(ui, m.bytes);
        }
    }
    ui->memory_count = kept;
    ui->next_memory = 0;
}

int sw_text_width(sw_ui *ui, const char *text) {
    check_frame(ui, "sw_text_width");
    if (!text) {
        misuse("sw_text_width", "text is NULL; pass a string, such as \"\"");
    }
    return (int)ceilf(text_width(ui, text, TEXT_PX, false));
}

int sw_text_height(sw_ui *ui) {
    check_frame(ui, "sw_text_height");
    return (int)ceilf(text_height(ui, TEXT_PX));
}

/* Painting. */

/* Logical to buffer pixels, rounding each edge, so boxes that touch in
 * logical pixels still touch at any scale. */
static struct rect to_buffer(const sw_ui *ui, float x, float y, float w,
                             float h) {
    float s = (float)ui->scale120 / 120;
    int x0 = iround(x * s), y0 = iround(y * s);
    int x1 = iround((x + w) * s), y1 = iround((y + h) * s);
    return (struct rect){ x0, y0, x1 - x0, y1 - y0 };
}

/* A node's corners in buffer pixels, as they fit in r. unset is for those
 * without a style. */
static struct corners node_corners(const sw_ui *ui, const struct node *n,
                                   struct rect r, float unset) {
    struct corners c;

    for (int i = 0; i < 4; i++) {
        float radius = n->radius.at[i] >= 0 ? n->radius.at[i] : unset;
        c.at[i] = scaled(ui, radius);
    }
    return canvas_fit(r, c);
}

/* The corners of what is line pixels inside. */
static struct corners inner_corners(struct corners c, int line) {
    for (int i = 0; i < 4; i++)
        c.at[i] = fmaxf(0, c.at[i] - (float)line);
    return c;
}

static struct rect node_rect(const sw_ui *ui, int id) {
    const struct layout_node *l = &ui->layout[id];
    return to_buffer(ui, l->x, l->y, l->width, l->height);
}

/* Text from x: at the top of r, as in CSS, or centred in it (buttons). */
static void paint_text(sw_ui *ui, int x, struct rect r, const char *text,
                       int px, bool bold, uint32_t argb, bool centre) {
    sw__text_size(ui, px);
    struct tiny_font_metrics m = tiny_font_metrics(ui->font);
    int top = centre ? (r.h - (m.ascender - m.descender)) / 2 : 0;
    int baseline = r.y + top + m.ascender;
    canvas_text(&ui->canvas, ui->font, x, baseline, text, bold, argb);
}

/* As many characters as fit in r and an ellipsis. False if the text fits. */
static bool paint_truncated(sw_ui *ui, const struct node *n, struct rect r) {
    char *text = ui->arena + n->text_at;
    const char *end = text;

    sw__text_size(ui, n->text_px);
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

/* A label that may wrap. */
static void paint_lines(sw_ui *ui, int id, struct rect r) {
    const struct node *n = &ui->nodes[id];
    int room = label_room(ui, id);
    const char *text = text_at(ui, n->text_at);

    sw__text_size(ui, n->text_px);
    struct tiny_font_metrics m = tiny_font_metrics(ui->font);
    while (text) {
        struct text_line line = canvas_next_line(ui->font, &text, room, n->tab);
        int width = line.width + (n->bold ? 1 : 0);
        int x = n->align == ALIGN_RIGHT    ? r.x + r.w - width
                : n->align == ALIGN_CENTER ? r.x + (r.w - width) / 2
                                           : r.x;
        /* Skip what is scrolled out of sight. */
        struct rect seen = canvas_bounds(
            &ui->canvas,
            (struct rect){ 0, r.y - (m.ascender - m.descender),
                           ui->canvas.width, 3 * (m.ascender - m.descender) });
        if (seen.h > 0) {
            char *end = ui->arena + (line.end - ui->arena);
            char saved = *end;
            *end = 0;
            paint_text(ui, x, r, line.start, n->text_px, n->bold, n->content,
                       false);
            *end = saved;
        }
        r.y += m.ascender - m.descender;
    }
}

static float view_width(const struct layout_node *l) {
    return l->scroll->max > 0 ? fmaxf(0, l->width - SCROLL_GUTTER) : l->width;
}

/* The same viewport edges constrain pointer hits and painting. */
static bool in_views(const sw_ui *ui, int id, float x, float y) {
    for (int v = ui->nodes[id].viewport; v; v = ui->nodes[v].viewport) {
        const struct layout_node *l = &ui->layout[v];
        if (x < l->x || x >= l->x + view_width(l) || y < l->y ||
            y >= l->y + l->height)
            return false;
    }
    return true;
}

bool ui_drag_text(sw_ui *ui) {
    const struct hit *h = NULL;

    for (int i = 0; i < ui->last_hit_count && !h; i++)
        if (ui->last_hits[i].id == ui->focus)
            h = &ui->last_hits[i];
    if (!h || !h->advance)
        return false;
    /* What is in sight of it. */
    float left = h->x, top = h->y, right = left + h->w, bottom = top + h->h;
    for (int v = ui->nodes[h->node].viewport; v; v = ui->nodes[v].viewport) {
        const struct layout_node *l = &ui->layout[v];
        left = fmaxf(left, l->x);
        top = fmaxf(top, l->y);
        right = fminf(right, l->x + view_width(l));
        bottom = fminf(bottom, l->y + l->height);
    }
    /* The further out, the faster, up to 10 lines at a time. */
    float x = (float)ui->pointer_x, y = (float)ui->pointer_y;
    float across = 20 * h->advance, down = 10 * h->line;
    ui_point(ui, h->id, (int)fminf(right + across, fmaxf(left - across, x)),
             (int)fminf(bottom + down, fmaxf(top - down, y)), true);
    return x < left || x >= right || (h->many && (y < top || y >= bottom));
}

static bool move_view(struct layout_scroll *scroll, float delta) {
    float old = scroll->offset;
    scroll->offset = fminf(scroll->max, fmaxf(0, old + delta));
    return old != scroll->offset;
}

static bool points_at(const sw_ui *ui, int id) {
    const struct layout_node *l = &ui->layout[id];
    float x = ui->pointer_x, y = ui->pointer_y;
#ifdef SWAN_BACKDROP
    if (ui->input_blocked)
        return false;
#endif
    return !ui->nodes[id].hidden && ui->pointer_inside && x >= l->x &&
           x < l->x + l->width && y >= l->y && y < l->y + l->height &&
           in_views(ui, id, x, y);
}

/* Is node inside around, or the same? A parent comes before its children. */
static bool inside(const sw_ui *ui, int node, int around) {
    while (node > around)
        node = ui->layout[node].parent;
    return node == around;
}

/* What has the pointer, rather than what is painted below it: the topmost
 * widget there in the last frame that takes the mouse or shows more than text,
 * or 0. *hit is its entry in last_hits, or -1. */
static int node_at(const sw_ui *ui, float x, float y, int *hit) {
    int h = ui->last_hit_count - 1;

    /* Both are in the order they were made, and the last is on top. */
    for (int id = ui->count - 1; id > 0; id--) {
        const struct node *n = &ui->nodes[id];
        const struct layout_node *l = &ui->layout[id];

        while (h >= 0 && ui->last_hits[h].node > id)
            h--;
        if (n->hidden)
            continue;
        bool takes =
            h >= 0 && ui->last_hits[h].node == id && ui->last_hits[h].takes;
        if (!takes && !n->has_bg && !n->hovers && n->kind != K_SPACE &&
            n->kind != K_CUSTOM && n->title_at == NO_TEXT)
            continue;
        if (x >= l->x && x < l->x + l->width && y >= l->y &&
            y < l->y + l->height && in_views(ui, id, x, y)) {
            *hit = takes ? h : -1;
            return id;
        }
    }
    *hit = -1;
    return 0;
}

/* The next view after v, or the first, that the wheel and the thumb can reach.
 * *from starts at -1. What covers a view keeps it, unless it is inside. */
static struct viewport *view_under(const sw_ui *ui, struct viewport *v,
                                   int *from) {
    int hit;

    if (*from < 0)
        *from = node_at(ui, (float)ui->pointer_x, (float)ui->pointer_y, &hit);
    for (v = v ? v->next : ui->views; v; v = v->next) {
        if (points_at(ui, v->node) &&
            (v->node > *from || inside(ui, *from, v->node))) {
            *from = v->node;
            return v;
        }
    }
    return NULL;
}

bool sw__scroll(sw_ui *ui, float delta) {
    int from = -1;

    for (struct viewport *v = NULL; (v = view_under(ui, v, &from));) {
        if (move_view(&v->scroll, delta)) {
            ui->pressed = UI_NO_WIDGET;
            return true;
        }
    }
    return false;
}

static struct viewport *view_of(const sw_ui *ui, int node) {
    struct viewport *v = ui->views;
    while (v && v->node != node)
        v = v->next;
    return v;
}

bool sw__scroll_side(sw_ui *ui, float delta) {
    int from = -1;

    for (struct viewport *v = NULL; (v = view_under(ui, v, &from));) {
        float to = fminf(v->side_max, fmaxf(0, v->side + delta));
        if (to != v->side) {
            v->side = to;
            return true;
        }
    }
    return false;
}

/* Tab may focus an input outside a viewport. Reveal it from the inside
 * out, accounting for each inner movement before checking its parent. */
static void reveal_part(sw_ui *ui, int id, float y, float h) {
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

void sw__reveal(sw_ui *ui, int id) {
    reveal_part(ui, id, ui->layout[id].y, ui->layout[id].height);
}

static float line_height(sw_ui *ui, const struct node *n) {
    return text_height(ui, n->text_px);
}

/* The column after len bytes of a line. */
static int visual_column(const char *line, size_t len, int tab) {
    int column = 0;
    for (const char *p = line; p < line + len;)
        column = canvas_next_column(utf8_next(&p), column, tab);
    return column;
}

/* Follow the caret of a sw_textarea as it moves. True if that scrolls. */
static bool reveal_caret(sw_ui *ui) {
    bool any = false;

    for (int id = 1; ui->has_inputs && id < ui->count; id++) {
        const struct node *n = &ui->nodes[id];
        struct editor *e = n->many ? ui_editor(ui, n->identity) : NULL;
        if (!e || !e->moved)
            continue;
        e->moved = false;
        const struct layout_node *l = &ui->layout[id];
        const char *start = text_at(ui, n->text_at), *text = start;
        const char *caret = start + e->cursor;
        struct text_line at;
        int room = label_room(ui, id), line = -1;
        sw__text_size(ui, n->text_px);
        do {
            at = canvas_next_line(ui->font, &text, room, n->tab);
            line++;
        } while (text && text <= caret);
        int advance = tiny_font_metrics(ui->font).advance;
        float h = line_height(ui, n), pad = l->pad[LAYOUT_TOP];
        reveal_part(ui, id, l->y + (float)line * h, h + 2 * pad);
        struct viewport *v = view_of(ui, l->parent);
        if (n->one_line && v) {
            int column =
                visual_column(at.start, (size_t)(caret - at.start), n->tab);
            float x = to_logical(ui, column * advance);
            float inset = 2 * l->pad[LAYOUT_LEFT];
            float w = view_width(&ui->layout[l->parent]) - inset;
            /* Some letters ahead, to see what comes next. */
            float ahead = fminf(w / 4, to_logical(ui, 4 * advance));
            if (x < v->side + ahead)
                v->side = fmaxf(0, x - ahead);
            else if (x > v->side + w - ahead)
                v->side = x - w + ahead;
        }
        any = true;
    }
    return any;
}

static float thumb_height(const struct layout_node *l) {
    float h = l->height;
    return fminf(h * 0.8f, fmaxf(16, h * h / (h + l->scroll->max)));
}

static float thumb_top(const struct layout_node *l) {
    return l->y +
           (l->height - thumb_height(l)) * l->scroll->offset / l->scroll->max;
}

bool sw__scroll_press(sw_ui *ui) {
    int from = -1;

    for (struct viewport *v = NULL; (v = view_under(ui, v, &from));) {
        const struct layout_node *l = &ui->layout[v->node];
        if (v->scroll.max <= 0 || ui->pointer_x < l->x + view_width(l))
            continue;
        float inset = ui->pointer_y - thumb_top(l);
        if (inset < 0 || inset >= thumb_height(l)) {
            move_view(&v->scroll, inset < 0 ? -l->height : l->height);
        } else {
            ui->drag_view = v->identity;
            ui->drag_inset = inset;
        }
        return true;
    }
    return false;
}

bool sw__scroll_drag(sw_ui *ui) {
    for (struct viewport *v = ui->views; v; v = v->next) {
        if (v->identity != ui->drag_view)
            continue;
        const struct layout_node *l = &ui->layout[v->node];
        float travel = l->height - thumb_height(l);
        if (travel <= 0)
            break;
        float pos = ui->pointer_y - ui->drag_inset - l->y;
        return move_view(&v->scroll,
                         pos * v->scroll.max / travel - v->scroll.offset);
    }
    return false;
}

/* The built-in font is monospaced. Byte offsets stay in the editor,
 * columns are only used for hit testing and painting. */
static int column(const char *text, size_t offset) {
    const char *p = text;
    int col = 0;
    while (p < text + offset && utf8_next(&p))
        col++;
    return col;
}

/* Where the letters of a sw_input can be, in buffer pixels from its left. */
struct room {
    int left, width;
    int visible; /* whole letters, with the caret after them */
};

static struct room input_room(sw_ui *ui, int id, int advance) {
    const float *pad = ui->layout[id].pad;
    int left = iround(scaled(ui, pad[LAYOUT_LEFT]));
    int right = iround(scaled(ui, pad[LAYOUT_RIGHT]));
    int width = node_rect(ui, id).w - left - right;
    int visible = (width - 2) / advance;
    return (struct room){ left, width, visible > 0 ? visible : 0 };
}

/* How far into its room the text starts: below 0 when it is scrolled. */
static int input_start(const struct node *n, struct room room, int letters,
                       int scroll, int advance) {
    int used = letters < room.visible ? letters : room.visible;
    int spare = room.width - used * advance;
    /* Too long for its room, it is on the left until the end is shown. */
    if (letters > room.visible && !scroll)
        spare = 0;
    return (n->align == ALIGN_RIGHT    ? spare
            : n->align == ALIGN_CENTER ? spare / 2
                                       : 0) -
           scroll * advance;
}

static void input_hit(sw_ui *ui, int id, struct hit *h) {
    const struct node *n = &ui->nodes[id];
    sw__text_size(ui, n->text_px);
    int advance = tiny_font_metrics(ui->font).advance;
    const char *text = text_at(ui, n->text_at);
    struct room room = input_room(ui, id, advance);
    int scroll = 0, end = 0;
    if (!n->many)
        end = canvas_text_width(ui->font, text) / advance;
    if (ui->focus == n->identity && !n->many) {
        int visible = room.visible;
        int caret = column(text, ui->editor.cursor);
        scroll = ui->editor.scroll;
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
    if (n->many) {
        const struct layout_node *l = &ui->layout[id];
        h->many = true;
        h->tab = n->tab;
        h->indents = n->indents;
        h->line = line_height(ui, n);
        h->top = l->pad[LAYOUT_TOP];
        h->inset = l->pad[LAYOUT_LEFT];
        struct viewport *v = view_of(ui, l->parent);
        if (v) {
            float w = view_width(&ui->layout[l->parent]);
            float ahead = to_logical(ui, 4 * advance);
            v->side_max =
                n->one_line && n->full_w > w ? n->full_w - w + ahead : 0;
            v->side = fminf(v->side, v->side_max);
            h->inset -= v->side;
        }
        h->room = label_room(ui, id);
        h->text_px = n->text_px;
        int page = (int)(ui->layout[l->parent].height / h->line) - 1;
        h->page = page > 1 ? page : 1;
        return;
    }
    h->inset =
        to_logical(ui, room.left + input_start(n, room, end, scroll, advance));
}

/* The box of a field. Returns what is inside its border. */
static struct rect paint_field(sw_ui *ui, const struct node *n, struct rect r,
                               bool active) {
    const uint32_t *colors = ui->theme->colors;
    bool ghost = n->variant == VARIANT_GHOST;
    struct corners corners =
        node_corners(ui, n, r, ghost ? 0 : (float)ui->theme->radius);
    int border = iround(scaled(ui, active ? 2 : 1));
    if (ghost) {
        if (n->has_bg)
            canvas_fill_corners(&ui->canvas, r, corners, n->bg);
        return r;
    }
    canvas_fill_corners(&ui->canvas, r, corners,
                        colors[active ? SW_PRIMARY : SW_BASE_300]);
    struct rect inner = { r.x + border, r.y + border, r.w - 2 * border,
                          r.h - 2 * border };
    if (inner.w > 0 && inner.h > 0)
        canvas_fill_corners(&ui->canvas, inner, inner_corners(corners, border),
                            n->has_bg ? n->bg : colors[SW_BASE_200]);
    return inner;
}

/* One line of a sw_textarea, in its colours. mark is the first one that may
 * still matter. */
static void paint_line(sw_ui *ui, const struct node *n, struct rect r,
                       struct text_line line, int advance, int *mark) {
    const char *all = text_at(ui, n->text_at), *p = line.start;
    int last = n->marks + n->mark_count, column = 0;

    while (p < line.end) {
        size_t at = (size_t)(p - all), until = (size_t)(line.end - all);
        while (*mark < last && ui->marks[*mark].to <= at)
            ++*mark;
        uint32_t argb = n->content;
        if (*mark < last) {
            const struct mark *m = &ui->marks[*mark];
            size_t edge = m->from <= at ? m->to : m->from;
            if (m->from <= at)
                argb = m->argb;
            until = edge < until ? edge : until;
        }
        const char *from = p;
        int x = r.x + column * advance;
        while (p < all + until && *p != '\t') {
            utf8_next(&p);
            column++;
        }
        if (p > from && x < ui->canvas.width) {
            char *end = ui->arena + (p - ui->arena), keep = *end;
            *end = 0;
            paint_text(ui, x, r, from, n->text_px, n->bold, argb, false);
            *end = keep;
        }
        if (p < all + until) {
            p++;
            column = canvas_next_column('\t', column, n->tab);
        }
    }
}

/* The text of a sw_textarea, with the selection and the caret. */
static void paint_textarea(sw_ui *ui, int id) {
    const struct node *n = &ui->nodes[id];
    const struct layout_node *l = &ui->layout[id];
    const struct node *field = &ui->nodes[l->parent];
    struct rect box = node_rect(ui, l->parent), r = node_rect(ui, id);
    bool active = ui->focus == n->identity;
    const char *all = text_at(ui, n->text_at), *text = all;
    const struct editor *e = ui_editor(ui, n->identity);
    size_t len = strlen(all), cursor = e ? e->cursor : 0;
    size_t anchor = e ? e->anchor : 0;
    cursor = cursor < len ? cursor : len;
    anchor = anchor < len ? anchor : len;
    const char *caret = all + cursor;
    const char *from = all + (cursor < anchor ? cursor : anchor);
    const char *to = all + (cursor < anchor ? anchor : cursor);
    const uint32_t *colors = ui->theme->colors;
    uint32_t selected =
        mix(field->surface, colors[active ? SW_PRIMARY : SW_MUTED], 110);

    /* Text scrolls out of sight under the border, not over it. */
    int border = field->variant == VARIANT_GHOST
                     ? 0
                     : iround(scaled(ui, active ? 2 : 1));
    struct canvas saved = ui->canvas;
    ui->canvas.clipped = true;
    ui->canvas.clip = (struct rect){ box.x + border, box.y + border,
                                     box.w - 2 * border, box.h - 2 * border };
    ui->canvas.clip_corners = canvas_corners(0);

    int room = label_room(ui, id), mark = n->marks;
    sw__text_size(ui, n->text_px);
    struct tiny_font_metrics m = tiny_font_metrics(ui->font);
    int height = m.ascender - m.descender;
    const struct viewport *v = view_of(ui, l->parent);
    float side = v ? v->side : 0;
    r.x += iround(scaled(ui, l->pad[LAYOUT_LEFT] - side));
    r.y += iround(scaled(ui, l->pad[LAYOUT_TOP]));
    struct rect seen = canvas_bounds(
        &ui->canvas, (struct rect){ 0, 0, saved.width, saved.height });
    for (; text && r.y < seen.y + seen.h; r.y += height) {
        const char *start = text;
        struct text_line line = canvas_next_line(ui->font, &text, room, n->tab);
        if (r.y + height <= seen.y)
            continue;
        if (from < to && to > start && (!text || from < text)) {
            int a = from > start
                        ? visual_column(start, (size_t)(from - start), n->tab)
                        : 0;
            /* A selected line break shows as half a letter. */
            bool past = text && to >= text;
            const char *stop = past ? line.end : to;
            int b = visual_column(start, (size_t)(stop - start), n->tab);
            int left = a * m.advance, right = b * m.advance;
            if (past)
                right += m.advance / 2;
            canvas_fill(&ui->canvas,
                        (struct rect){ r.x + left, r.y, right - left, height },
                        selected);
        }
        paint_line(ui, n, r, line, m.advance, &mark);
        if (active && !ui->caret_hidden && caret >= start &&
            (!text || caret < text)) {
            int x = visual_column(start, (size_t)(caret - start), n->tab) *
                    m.advance;
            /* Spaces at the end of a line stick out of it. */
            x = x < room ? x : room;
            canvas_fill(
                &ui->canvas,
                (struct rect){ r.x + x, r.y, iround(scaled(ui, 1)), height },
                n->content);
        }
    }
    ui->canvas = saved;
}

static void paint_input(sw_ui *ui, int id) {
    const struct node *n = &ui->nodes[id];
    if (n->many) {
        paint_textarea(ui, id);
        return;
    }
    struct rect r = node_rect(ui, id);
    const uint32_t *colors = ui->theme->colors;
    bool active = ui->focus == n->identity;
    bool ghost = n->variant == VARIANT_GHOST;
    uint32_t bg = n->has_bg || ghost ? n->surface : colors[SW_BASE_200];
    uint32_t fg = n->has_text || n->has_bg || ghost ? n->content
                                                    : colors[SW_BASE_CONTENT];
    struct rect inner = paint_field(ui, n, r, active);
    if (inner.w <= 0 || inner.h <= 0)
        return;
    sw__text_size(ui, n->text_px);
    const char *text = text_at(ui, n->text_at);
    int advance = tiny_font_metrics(ui->font).advance;
    struct room room = input_room(ui, id, advance);
    if (room.width <= 0)
        return;
    struct canvas saved = ui->canvas;
    ui->canvas.clipped = true;
    ui->canvas.clip =
        (struct rect){ r.x + room.left, inner.y, room.width, inner.h };
    ui->canvas.clip_corners = canvas_corners(0);
    int x = r.x + room.left +
            input_start(n, room, canvas_text_width(ui->font, text) / advance,
                        active ? ui->editor.scroll : 0, advance);
    if (active) {
        int a = x + column(text, ui->editor.anchor) * advance;
        int b = x + column(text, ui->editor.cursor) * advance;
        if (a != b)
            canvas_fill(&ui->canvas,
                        (struct rect){ a < b ? a : b, inner.y + 2, abs(a - b),
                                       inner.h - 4 },
                        mix(bg, colors[SW_PRIMARY], 110));
        /* After text on the right, there is no room for it. */
        int thick = iround(scaled(ui, 1));
        int most = r.x + room.left + room.width - thick;
        if (!ui->caret_hidden)
            canvas_fill(&ui->canvas,
                        (struct rect){ b < most ? b : most, inner.y + 2, thick,
                                       inner.h - 4 },
                        fg);
    }
    paint_text(ui, x, r, text, n->text_px, n->bold, fg, true);
    ui->canvas = saved;
}

/* The public canvas is the first member so the callback can pass it
 * back to sw_canvas_fill without exposing the window's pixels. */
struct paint_target {
    sw_canvas canvas;
    struct canvas *dest;
    int x, y;
};

void sw_canvas_fill(const sw_canvas *canvas, sw_rect r, uint32_t argb) {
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

void sw_canvas_blit(const sw_canvas *canvas, const uint32_t *pixels) {
    const struct paint_target *target = (const struct paint_target *)canvas;
    canvas_blit(
        target->dest,
        (struct rect){ target->x, target->y, canvas->width, canvas->height },
        pixels);
}

void sw__canvas_image(const sw_canvas *canvas, struct rect r,
                      const uint32_t *pixels, struct stretch from) {
    const struct paint_target *target = (const struct paint_target *)canvas;
    r.x += target->x;
    r.y += target->y;
    if (from.w == r.w && from.h == r.h && from.x == 0 && from.y == 0 &&
        from.step_x == 1 && from.step_y == 1)
        canvas_blit(target->dest, r, pixels);
    else
        canvas_stretch(target->dest, r, pixels, from);
}

/* A line one logical pixel wide along the inside of r, around inner. */
static int edge_width(const sw_ui *ui) {
    int line = iround(scaled(ui, 1));
    return line < 1 ? 1 : line;
}

static void paint_edge(sw_ui *ui, struct rect r, struct corners corners,
                       uint32_t argb, uint32_t inner) {
    int line = edge_width(ui);
    canvas_fill_corners(&ui->canvas, r, corners, argb);
    r = (struct rect){ r.x + line, r.y + line, r.w - 2 * line, r.h - 2 * line };
    canvas_fill_corners(&ui->canvas, r, inner_corners(corners, line), inner);
}

/* Where a child surface goes: in whole logical pixels, as subsurfaces need, and
 * in a scroll view with a size that doesn't change with the position. */
static struct rect surface_box(const sw_ui *ui, int id) {
    const struct layout_node *l = &ui->layout[id];
    int x = iround(l->x), y = iround(l->y);
    return (struct rect){ x, y, iround(l->x + l->width) - x,
                          ui->nodes[id].viewport
                              ? iround(l->height)
                              : iround(l->y + l->height) - y };
}

static void paint_node(sw_ui *ui, int id) {
    const struct node *n = &ui->nodes[id];
    struct rect r = node_rect(ui, id);

    if (n->field) {
        /* The input inside comes right after it. */
        paint_field(ui, n, r, ui->focus == ui->nodes[id + 1].identity);
    } else if (n->has_bg && n->kind == K_DIV && n->variant == VARIANT_OUTLINE) {
        paint_edge(ui, r, node_corners(ui, n, r, 0), n->bg, n->surface);
    } else if (n->has_bg && n->kind != K_INPUT && n->kind != K_CUSTOM) {
        canvas_fill_corners(&ui->canvas, r, node_corners(ui, n, r, 0), n->bg);
    }
    const struct layout_node *box = &ui->layout[id];
    if (box->scroll && box->scroll->max > 0 && box->width >= SCROLL_GUTTER) {
        struct rect thumb = to_buffer(ui, box->x + box->width - 8,
                                      thumb_top(box), 4, thumb_height(box));
        canvas_fill_rounded(&ui->canvas, thumb, scaled(ui, 2),
                            ui->theme->colors[SW_MUTED]);
    }
    switch (n->kind) {
    case K_LABEL: {
        const struct layout_node *l = &ui->layout[id];
        struct rect inner =
            to_buffer(ui, l->x + l->pad[LAYOUT_LEFT], l->y + l->pad[LAYOUT_TOP],
                      l->width - l->pad[LAYOUT_LEFT] - l->pad[LAYOUT_RIGHT],
                      l->height - l->pad[LAYOUT_TOP] - l->pad[LAYOUT_BOTTOM]);
        const char *text = text_at(ui, n->text_at);
        int x = inner.x;
        if (n->fit) /* it still stands on the same line */
            inner.y += iround(scaled(ui, text_ascent(ui, n->full_px) -
                                             text_ascent(ui, n->text_px)));
        if (!n->one_line) {
            paint_lines(ui, id, inner);
            break;
        }
        if (n->truncate && paint_truncated(ui, n, inner)) {
            break;
        }
        if (n->align == ALIGN_CENTER || n->align == ALIGN_RIGHT) {
            sw__text_size(ui, n->text_px);
            int width = canvas_text_width(ui->font, text) + (n->bold ? 1 : 0);
            x += n->align == ALIGN_RIGHT ? inner.w - width
                                         : (inner.w - width) / 2;
        }
        paint_text(ui, x, inner, text, n->text_px, n->bold, n->content, false);
        break;
    }
    case K_INPUT:
        paint_input(ui, id);
        break;
    case K_CUSTOM: {
        if (!n->paint) {
            struct rect hole = scale_rect(surface_box(ui, id), ui->scale120);
            canvas_erase(&ui->canvas, hole, node_corners(ui, n, hole, 0));
            break;
        }
        if (r.w <= 0 || r.h <= 0) {
            break;
        }
        struct paint_target target = {
            .canvas = { r.w, r.h,
                        n->has_bg ? n->bg : ui->theme->colors[SW_PRIMARY],
                        n->parent_content, ui->theme->colors[SW_BASE_300] },
            .dest = &ui->canvas,
            .x = r.x,
            .y = r.y,
        };
        /* Clips don't nest: inside a sw_clip, that one counts. */
        struct corners corners = node_corners(ui, n, r, 0);
        bool round = canvas_rounded(corners) && !ui->canvas.clipped;
        if (round) {
            ui->canvas.clipped = true;
            ui->canvas.clip = r;
            ui->canvas.clip_corners = corners;
        }
        n->paint(&target.canvas, n->bytes ? ui->arena + n->data_at : NULL,
                 n->bytes);
        if (round)
            ui->canvas.clipped = false;
        break;
    }
    default:
        break;
    }
}

/* Custom drawing, relative to its node. */
static struct rect custom_rect(const sw_ui *ui, const struct paint *p) {
    const struct layout_node *l = &ui->layout[p->node];
    const struct node *n = &ui->nodes[p->node];
    float w = (float)p->r.w, h = (float)p->r.h;

    /* sw_space rounds the size it returns. What reaches its far edges
     * should still reach them. */
    if (n->sized && p->r.x + p->r.w == n->told_w)
        w = l->width - (float)p->r.x;
    if (n->sized && p->r.y + p->r.h == n->told_h)
        h = l->height - (float)p->r.y;
    return to_buffer(ui, l->x + (float)p->r.x, l->y + (float)p->r.y, w, h);
}

/* Damage snapshots use layout order independently of input identity. No pixel
 * copies. */
struct snapshot {
    struct rect bounds;
    uint32_t version;
    int parent;
    unsigned char kind;
    bool cached, background, hovered, disabled, overflow_y, direct;
    bool hidden;
    uint32_t window;     /* the window's own colour */
    struct corners hole; /* of a direct one */
    struct layout_scroll scroll;
    int told_w, told_h;
    uint64_t drawing;
    bool spills;
};

static struct rect intersect(struct rect a, struct rect b) {
    int x = a.x > b.x ? a.x : b.x, y = a.y > b.y ? a.y : b.y;
    int right = a.x + a.w < b.x + b.w ? a.x + a.w : b.x + b.w;
    int bottom = a.y + a.h < b.y + b.h ? a.y + a.h : b.y + b.h;
    return (struct rect){ x, y, right > x ? right - x : 0,
                          bottom > y ? bottom - y : 0 };
}

static bool empty(struct rect r) {
    return r.w <= 0 || r.h <= 0;
}

/* Is r, with its own corners, all inside box with its corners? */
static bool inside_rounded(struct rect r, struct corners own, struct rect box,
                           struct corners corners) {
    struct rect both = intersect(r, box);
    if (both.w != r.w || both.h != r.h)
        return false;
    int left = r.x - box.x, right = box.x + box.w - r.x - r.w;
    int top = r.y - box.y, bottom = box.y + box.h - r.y - r.h;
    for (int i = 0; i < 4; i++) {
        int across = i == TOP_LEFT || i == BOTTOM_LEFT ? left : right;
        int down = i == TOP_LEFT || i == TOP_RIGHT ? top : bottom;
        /* How far apart the centres of the two curves are. */
        float more = corners.at[i] - own.at[i];
        float x = more - (float)across, y = more - (float)down;
        if (x > 0 && y > 0 && x * x + y * y > more * more)
            return false;
    }
    return true;
}

/* The part of r, something of this node, that its scroll views show. */
static struct rect in_sight(const sw_ui *ui, int node, struct rect r) {
    for (int v = ui->nodes[node].viewport; v; v = ui->nodes[v].viewport) {
        const struct layout_node *l = &ui->layout[v];
        r = intersect(r, to_buffer(ui, l->x, l->y, view_width(l), l->height));
    }
    return r;
}

/* The buffer pixels that a step of painting may touch. */
static struct rect paint_reach(sw_ui *ui, const struct paint *p) {
    struct rect r = p->type == P_NODE      ? node_rect(ui, p->node)
                    : p->type == P_TEXT_IN ? node_rect(ui, p->node)
                                           : custom_rect(ui, p);
    if (p->type == P_TEXT) {
        sw__text_size(ui, TEXT_PX);
        struct tiny_font_metrics m = tiny_font_metrics(ui->font);
        r.w = canvas_text_width(ui->font, text_at(ui, p->text_at));
        r.h = m.ascender - m.descender;
    } else if (p->type == P_PATH) {
        /* A path may go to the edge, and its line past it. */
        int out = (int)ceilf(scaled(ui, p->thickness));
        r = (struct rect){ r.x - out, r.y - out, r.w + 2 * out, r.h + 2 * out };
    }
    return in_sight(ui, p->node, r);
}

/* The colour behind r with its own corners, before paint[at]. False if it isn't
 * one opaque colour: a child surface shows only itself, so it needs to know. */
static bool plain_background(sw_ui *ui, int at, struct rect r,
                             struct corners own, uint32_t *color) {
    for (int i = at - 1; i >= 0; i--) {
        const struct paint *p = &ui->paint[i];
        const struct node *n = &ui->nodes[p->node];
        /* Kinds that paint their background and nothing else. */
        bool box = p->type == P_NODE && !n->field &&
                   (n->kind == K_ROOT || n->kind == K_DIV ||
                    n->kind == K_SPACE || n->kind == K_SPACER);
        if (p->type == P_CLIP_BEGIN || p->type == P_CLIP_END ||
            (box && !n->has_bg) || n->hidden ||
            empty(intersect(r, paint_reach(ui, p))))
            continue;
        if (!box)
            return false;
        struct rect inner = node_rect(ui, p->node);
        struct corners corners = node_corners(ui, n, inner, 0);
        *color = n->bg;
        if (n->kind == K_DIV && n->variant == VARIANT_OUTLINE) {
            int line = edge_width(ui);
            inner = (struct rect){ inner.x + line, inner.y + line,
                                   inner.w - 2 * line, inner.h - 2 * line };
            corners = inner_corners(corners, line);
            *color = n->surface;
        }
        /* The surface has square corners. A solid window hides them. */
        if (ui_see_through(ui))
            own = canvas_corners(0);
        return *color >> 24 == 255 && inside_rounded(r, own, inner, corners);
    }
    *color = ui->theme->colors[SW_BASE_100];
    return !ui_see_through(ui);
}

/* The last node's natural size, in each direction that its styles leave open.
 * It still stretches, and one that grows starts from nothing, so that it can
 * be smaller than this. */
void sw__default_size(sw_ui *ui, float w, float h) {
    struct layout_node *l = &ui->layout[ui->count - 1];
    const struct layout_node *p = &ui->layout[l->parent];
    bool grows = !p->columns && l->grow > 0;

    if (l->w_mode == LAYOUT_AUTO && !(grows && p->dir == LAYOUT_ROW))
        l->natural_w = w;
    if (l->h_mode == LAYOUT_AUTO && !(grows && p->dir == LAYOUT_COL))
        l->natural_h = h;
    l->shrinks = true;
    ui->nodes[ui->count - 1].fills = true;
}

void sw__moving_node(sw_ui *ui) {
    ui->nodes[ui->count - 1].moves = true;
}

void sw__surface_node(sw_ui *ui) {
    ui->nodes[ui->count - 1].on_surface = true;
}

/* The part of a drawing's box that is in the window and its scroll views,
 * rounded outwards. The window hides the excess. */
static struct rect shown_part(const sw_ui *ui, const struct node *n,
                              struct rect box) {
    struct rect part =
        intersect(box, (struct rect){ 0, 0, ui->width, ui->height });
    for (int v = n->viewport; v; v = ui->nodes[v].viewport) {
        const struct layout_node *l = &ui->layout[v];
        int x = (int)floorf(l->x), y = (int)floorf(l->y);
        part = intersect(
            part, (struct rect){ x, y, (int)ceilf(l->x + view_width(l)) - x,
                                 (int)ceilf(l->y + l->height) - y });
    }
    return part;
}

enum ui_motion ui_motion(const sw_ui *ui) {
    enum ui_motion motion = UI_STILL;
#ifdef SWAN_BACKDROP
    if (ui->input_blocked)
        return motion;
#endif
    for (int i = 0; i < ui->paint_count; i++) {
        const struct paint *p = &ui->paint[i];
        const struct node *n = &ui->nodes[p->node];
        if (p->type != P_NODE || !n->moves || n->hidden ||
            empty(shown_part(ui, n, surface_box(ui, p->node))))
            continue;
        if (n->paint) /* it isn't on a surface */
            return UI_CANVAS_MOVES;
        motion = UI_SURFACES_MOVE;
    }
    return motion;
}

/* Child surfaces sit below the window and show through holes in it, so what
 * the window paints clips and covers them. Drawings inside a sw_clip, or on
 * more than a plain colour, are left to the canvas. */
void sw__place_surfaces(sw_ui *ui, surface_place_fn place) {
#ifdef SWAN_BACKDROP
    if (ui->input_blocked)
        return;
#endif
    bool clipped = false;
    for (int i = 0; i < ui->paint_count; i++) {
        const struct paint *p = &ui->paint[i];
        if (p->type == P_CLIP_BEGIN || p->type == P_CLIP_END)
            clipped = p->type == P_CLIP_BEGIN;
        struct node *n = &ui->nodes[p->node];
        if (p->type != P_NODE || !n->on_surface)
            continue;
        struct surface_place at = { .box = surface_box(ui, p->node) };
        struct rect pixels = scale_rect(at.box, ui->scale120);
        at.width = pixels.w;
        at.height =
            n->viewport ? scale_length(at.box.h, ui->scale120) : pixels.h;
        at.crop = shown_part(ui, n, at.box);
        bool whole = !memcmp(&at.crop, &at.box, sizeof at.box);
        struct rect crop = scale_rect(at.crop, ui->scale120);
        struct corners round =
            whole ? node_corners(ui, n, crop, 0) : canvas_corners(0);
        if (clipped || n->hidden || at.width <= 0 || at.height <= 0 ||
            !plain_background(ui, i, crop, round, &at.background))
            at.crop = (struct rect){ 0 };
        /* Even with nothing to show, so it keeps its place in the pool. */
        if (place(ui, &at, n->bytes ? ui->arena + n->data_at : NULL,
                  n->bytes)) {
            n->paint = NULL;
        } else if (!n->paint) {
            ui->surface_lost = true;
        }
    }
}

void sw__place_images(sw_ui *ui,
                      void (*paint)(const sw_canvas *, const void *, size_t),
                      image_place_fn place) {
    for (int id = 1; id < ui->count; id++) {
        struct node *n = &ui->nodes[id];
        if (n->kind != K_CUSTOM || n->paint != paint)
            continue;
        struct rect r = node_rect(ui, id);
        struct rect all = { 0, 0, ui->canvas.width, ui->canvas.height };
        struct image_spot spot = {
            .w = r.w,
            .h = r.h,
            .shown = !n->hidden && !empty(intersect(in_sight(ui, id, r), all)),
            .has_bg = n->has_bg,
        };
        /* In a cached div it is painted again when this changes. */
        n->drawing = place(ui, ui->arena + n->data_at, &spot);
    }
}

static void damage(struct frame_cache *c, struct rect r) {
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
static void keep_sizes(sw_ui *ui) {
    enum { TRIES = 4 }; /* an app may never settle: r.w can change r.w */
    bool wrong = false;

    ui->size_count = 0;
    for (int id = 1; id < ui->count; id++) {
        const struct node *n = &ui->nodes[id];
        if (!n->sized && !n->asked)
            continue;
        struct space_size size = {
            .id = n->identity,
            .w = iround(ui->layout[id].width),
            .h = iround(ui->layout[id].height),
        };
        if (n->asked)
            inner_size(ui, id, &size.w, &size.h);
        wrong |= size.w != n->told_w || size.h != n->told_h;
        reserve((void **)&ui->sizes, &ui->size_capacity, ui->size_count + 1,
                sizeof *ui->sizes);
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

static uint64_t hash_int(uint64_t hash, int value) {
    hash = (hash ^ (uint32_t)value) * UINT64_C(0x9e3779b97f4a7c15);
    return hash ^ hash >> 32;
}

static uint64_t hash_floats(uint64_t hash, const float *values, int count) {
    for (int i = 0; i < count; i++) {
        int bits;
        memcpy(&bits, &values[i], sizeof bits);
        hash = hash_int(hash, bits);
    }
    return hash;
}

static uint64_t hash_letters(uint64_t hash, const char *text) {
    for (; *text; text++)
        hash = hash_int(hash, *text);
    return hash_int(hash, 0);
}

/* All that paint_node goes by for a box or a label, but for the theme, and its
 * place, which has to be the same too. Others are always painted. */
static uint64_t hash_node(const sw_ui *ui, int id) {
    const struct node *n = &ui->nodes[id];
    const struct layout_node *l = &ui->layout[id];
    const float place[] = { l->x, l->y, l->width, l->height };
    uint64_t h = hash_int(n->kind, n->variant);

    h = hash_int(hash_int(h, n->has_bg), (int)n->bg);
    h = hash_int(hash_int(h, (int)n->surface), (int)n->content);
    h = hash_int(hash_int(h, n->text_px), n->full_px);
    h = hash_int(hash_int(h, n->bold), n->fit);
    h = hash_int(hash_int(h, n->align), n->tab);
    h = hash_int(hash_int(h, n->one_line), n->truncate);
    h = hash_floats(h, place, 4);
    h = hash_floats(h, l->pad, 4);
    h = hash_floats(h, n->radius.at, 4);
    return n->text_at == NO_TEXT ? h : hash_letters(h, text_at(ui, n->text_at));
}

/* What everything looks like, to paint only what changed: each box and label,
 * and what is drawn in each space. In a cached div the version says that, but a
 * control there changes with the mouse. */
static void look_over_drawings(sw_ui *ui) {
    uint64_t clip = 0; /* what a sw_clip leaves of the nodes in it */
    int last = 0;      /* the node before it: what it is drawn over */

    for (int i = 0; i < ui->paint_count; i++) {
        const struct paint *p = &ui->paint[i];
        struct node *n = &ui->nodes[p->node];
        const struct layout_node *l = &ui->layout[p->node];
        if (p->type == P_CLIP_END) {
            clip = 0;
            continue;
        }
        if (p->type == P_NODE) {
            last = p->node;
            /* A field is always painted, and its text can be long. */
            if (!n->owner && n->kind != K_INPUT)
                n->drawing = hash_node(ui, p->node) ^ clip;
            /* Text can stick out of a label. */
            n->spills = n->kind == K_LABEL &&
                        ((!n->truncate && n->least_w > l->width + 0.01f) ||
                         l->natural_h > l->height);
            continue;
        }
        /* A path may leave its grid. */
        if (n->kind != K_SPACE || p->type == P_TEXT || p->type == P_PATH ||
            p->r.x < 0 || p->r.y < 0 ||
            (float)(p->r.x + p->r.w) > l->width + 0.5f ||
            (float)(p->r.y + p->r.h) > l->height + 0.5f)
            n->spills |= p->type != P_TEXT_IN;
        if (n->owner && !n->pointer_count)
            continue;
        uint64_t h = hash_int(n->drawing ^ clip, p->type);
        h = hash_int(hash_int(h, p->r.x), p->r.y);
        h = hash_int(hash_int(h, p->r.w), p->r.h);
        h = hash_int(hash_int(h, p->radius), (int)p->argb);
        h = hash_int(hash_int(h, (int)p->line), p->px + 256 * p->bold);
        h = hash_int(hash_int(h, p->align), last);
        if (p->type == P_LINE || p->type == P_ARC || p->type == P_PATH)
            h = hash_floats(hash_floats(h, p->at, 4), &p->thickness, 1);
        if (p->type == P_TEXT || p->type == P_TEXT_IN || p->type == P_PATH)
            h = hash_letters(h, text_at(ui, p->text_at));
        n->drawing = h;
        if (p->type == P_CLIP_BEGIN)
            clip = h;
    }
}

static void prepare_damage(sw_ui *ui, struct frame_cache *c) {
    if (ui->has_cache)
        look_over_drawings(ui);
    int width = ui->canvas.width, height = ui->canvas.height;
    /* A title can be over anything, so paint it all as it comes and goes. */
    bool full =
        !ui->has_cache || c->title || ui->titled || c->count != ui->count ||
        c->width != width || c->height != height || c->scale != ui->scale120 ||
        c->theme.radius != ui->theme->radius ||
        memcmp(c->theme.colors, ui->theme->colors, sizeof c->theme.colors);
    c->width = width;
    c->height = height;
    c->scale = ui->scale120;
    c->theme = *ui->theme;
    c->title = ui->titled != 0;
    c->damage_count = 0;
    c->count = ui->has_cache ? ui->count : 0;
    int out = iround(scaled(ui, 4)); /* letters can stick out a little */
    reserve((void **)&c->nodes, &c->capacity, c->count, sizeof *c->nodes);
    for (int i = 0; i < c->count; i++) {
        struct node *n = &ui->nodes[i];
        int parent = ui->layout[i].parent;
        struct rect r = node_rect(ui, i);
        struct snapshot next = {
            .bounds = r,
            .version = n->version,
            .parent = parent,
            .kind = n->kind,
            .cached = n->cached,
            .disabled = n->disabled,
            .told_w = n->told_w,
            .told_h = n->told_h,
            .drawing = n->drawing,
            .spills = n->spills,
            .direct = n->kind == K_CUSTOM && !n->paint,
            .hovered = n->hovered,
            .hidden = n->hidden,
            .window = i           ? 0
                      : ui->clear ? 1
                                  : n->bg,
            .background = n->has_bg,
        };
        if (next.direct)
            next.hole = n->radius;
        next.overflow_y = n->overflow_y;
        if (n->overflow_y)
            next.scroll = *ui->layout[i].scroll;
        struct snapshot *old = &c->nodes[i];
        if (!full) {
            if (old->kind != n->kind || old->direct != next.direct ||
                old->hidden != next.hidden ||
                memcmp(&old->hole, &next.hole, sizeof next.hole) ||
                old->parent != parent || old->cached != n->cached ||
                (old->background != n->has_bg && !n->hovers) ||
                old->window != next.window ||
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
                if (n->kind == K_INPUT || old->version != next.version ||
                    old->disabled != next.disabled ||
                    old->told_w != next.told_w || old->told_h != next.told_h ||
                    old->hovered != next.hovered ||
                    old->drawing != next.drawing || (n->moves && n->paint)) {
                    damage(c, ui->nodes[n->owner].region);
                }
            } else if (!next.direct && /* the hole stays */
                       (old->drawing != next.drawing || n->field ||
                        n->kind == K_INPUT || n->kind == K_CUSTOM)) {
                /* What is drawn outside its box could be anywhere. */
                if (n->spills || old->spills)
                    full = true;
                else if (n->has_bg || old->background || n->field ||
                         (!ui->layout[i].container && n->kind != K_SPACER))
                    damage(c, (struct rect){ r.x - out, r.y - out,
                                             r.w + 2 * out, r.h + 2 * out });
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
static bool clip_to_views(sw_ui *ui, const struct paint *p) {
    int v = ui->nodes[p->node].viewport;
    if (!v)
        return true;
    struct canvas *c = &ui->canvas;
    struct rect clip =
        c->limited ? c->limit : (struct rect){ 0, 0, c->width, c->height };
    for (; v; v = ui->nodes[v].viewport) {
        const struct layout_node *l = &ui->layout[v];
        clip = intersect(clip,
                         to_buffer(ui, l->x, l->y, view_width(l), l->height));
    }
    if (empty(clip))
        return false;
    c->limited = true;
    c->limit = clip;
    if (p->type == P_TEXT)
        return true; /* its size isn't known here */
    struct rect r =
        p->type == P_NODE ? node_rect(ui, p->node) : custom_rect(ui, p);
    return r.y < clip.y + clip.h && r.y + r.h > clip.y;
}

static void paint_text_in(sw_ui *ui, const struct paint *p) {
    struct canvas saved = ui->canvas;
    struct rect r = custom_rect(ui, p), box = node_rect(ui, p->node);
    const char *text = text_at(ui, p->text_at);

    if (saved.limited)
        box = intersect(box, saved.limit);
    if (empty(box))
        return;
    ui->canvas.limited = true;
    ui->canvas.limit = box;
    sw__text_size(ui, p->px);
    int width = canvas_text_width(ui->font, text) + (p->bold ? 1 : 0);
    int x = p->align == ALIGN_LEFT    ? r.x
            : p->align == ALIGN_RIGHT ? r.x + r.w - width
                                      : r.x + (r.w - width) / 2;
    paint_text(ui, x, r, text, p->px, p->bold, p->argb, true);
    ui->canvas = saved;
}

static void paint_path(sw_ui *ui, const struct paint *p) {
    const char *path = text_at(ui, p->text_at);
    const struct layout_node *l = &ui->layout[p->node];
    /* As large as fits, in the middle, and from a whole pixel, so that
     * the same icon looks the same everywhere. */
    float size = (float)(p->r.w < p->r.h ? p->r.w : p->r.h);
    float x = l->x + (float)p->r.x + ((float)p->r.w - size) / 2;
    float y = l->y + (float)p->r.y + ((float)p->r.h - size) / 2;
    if (size <= 0)
        return;
    if (!p->draw_path(&ui->canvas, path, (float)iround(scaled(ui, x)),
                      (float)iround(scaled(ui, y)), scaled(ui, size) / p->at[0],
                      scaled(ui, p->thickness), p->argb))
        misuse("sw_path",
               "can't read \"%s\"; pass the d of an SVG path, or an icon from "
               "swan-icons.h",
               path);
}

static void paint_all(sw_ui *ui) {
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
                    region = intersect(region, ui->canvas.limit);
                }
                if (empty(region)) {
                    continue;
                }
                ui->canvas.limited = true;
                ui->canvas.limit = region;
            }
        }
        if (ui->nodes[p->node].hidden && p->type != P_CLIP_BEGIN &&
            p->type != P_CLIP_END)
            continue;
        switch (p->type) {
        case P_NODE:
            paint_node(ui, p->node);
            break;
        case P_FILL:
            canvas_fill_rounded(&ui->canvas, custom_rect(ui, p),
                                scaled(ui, (float)p->radius), p->argb);
            break;
        case P_BORDER: {
            struct rect r = custom_rect(ui, p);
            paint_edge(
                ui, r,
                canvas_fit(r, canvas_corners(scaled(ui, (float)p->radius))),
                p->line, p->argb);
            break;
        }
        case P_LINE: {
            const struct layout_node *l = &ui->layout[p->node];
            canvas_line(
                &ui->canvas, scaled(ui, l->x + p->at[0]),
                scaled(ui, l->y + p->at[1]), scaled(ui, l->x + p->at[2]),
                scaled(ui, l->y + p->at[3]), scaled(ui, p->thickness), p->argb);
            break;
        }
        case P_ARC:
            canvas_arc(&ui->canvas, custom_rect(ui, p),
                       scaled(ui, p->thickness), p->at[0], p->at[1], p->argb);
            break;
        case P_PATH:
            paint_path(ui, p);
            break;
        case P_TEXT_IN:
            paint_text_in(ui, p);
            break;
        case P_TEXT: {
            struct rect at = custom_rect(ui, p);
            sw__text_size(ui, TEXT_PX);
            canvas_text(&ui->canvas, ui->font, at.x,
                        at.y + tiny_font_metrics(ui->font).ascender,
                        text_at(ui, p->text_at), false, p->argb);
            break;
        }
        case P_CLIP_BEGIN:
            ui->canvas.clipped = true;
            ui->canvas.clip = custom_rect(ui, p);
            ui->canvas.clip_corners = canvas_fit(
                ui->canvas.clip, canvas_corners(scaled(ui, (float)p->radius)));
            break;
        case P_CLIP_END:
            ui->canvas.clipped = false;
            break;
        }
    }
    ui->canvas = saved;
}

static const char *layout_name(const sw_ui *ui, int id) {
    const struct layout_node *l = &ui->layout[id];

    if (ui->nodes[id].kind != K_DIV) {
        return kind_names[ui->nodes[id].kind];
    }
    return l->columns > 0 ? "grid" : l->dir == LAYOUT_ROW ? "row" : "col";
}

static void dump_layout(const sw_ui *ui) {
    fprintf(stderr, "swan: layout\n");
    for (int i = 0; i < ui->count; i++) {
        const struct layout_node *l = &ui->layout[i];
        int depth = 0;
        for (int p = l->parent; p != LAYOUT_NONE; p = ui->layout[p].parent) {
            depth++;
        }
        fprintf(stderr, "  %*s%s", depth * 2, "", layout_name(ui, i));
        if (ui->nodes[i].text_at != NO_TEXT) {
            fprintf(stderr, " \"%s\"", text_at(ui, ui->nodes[i].text_at));
        }
        fprintf(stderr, " at %g,%g size %g x %g\n", (double)l->x, (double)l->y,
                (double)l->width, (double)l->height);
    }
}

void ui_render(sw_ui *ui, uint32_t *pixels, int width, int height) {
    ui_render_cached(ui, pixels, width, height, NULL);
}

static struct hit *hit_under(const sw_ui *ui) {
    uint64_t id = ui->pointer_inside
                      ? ui_widget_at(ui, ui->pointer_x, ui->pointer_y)
                      : UI_NO_WIDGET;
    for (int i = ui->last_hit_count - 1; id && i >= 0; i--) {
        if (ui->last_hits[i].id == id)
            return &ui->last_hits[i];
    }
    return NULL;
}

static bool is_node(const sw_ui *ui, int node, uint64_t id) {
    for (int i = 0; i < ui->last_hit_count; i++) {
        if (ui->last_hits[i].node == node)
            return ui->last_hits[i].id == id;
    }
    return false;
}

static uint64_t hover_under(const sw_ui *ui) {
    return ui->pointer_inside ? ui_hover_at(ui, ui->pointer_x, ui->pointer_y)
                              : UI_NO_WIDGET;
}

/* The pointer is over the topmost widget there and every div around it, as
 * with :hover in CSS. A widget that is held keeps it from the others, but not
 * from an sw_s.hover inside it. Call before a new frame replaces the nodes. */
static void find_over(sw_ui *ui) {
    const struct hit *top = hit_under(ui);

    int from = top ? top->node : 0, unused;
    /* What sw_s.hover goes by: it may be something that takes no clicks. */
    int seen = ui->pointer_inside ? node_at(ui, (float)ui->pointer_x,
                                            (float)ui->pointer_y, &unused)
                                  : 0;

    if (ui->pressed) {
        while (from && !is_node(ui, from, ui->pressed))
            from = ui->layout[from].parent;
        seen = from ? seen : 0;
    }
    for (int i = 0; i < ui->last_hit_count; i++) {
        struct hit *hit = &ui->last_hits[i];
        int node = hit->takes ? from : seen;
        while (node > hit->node)
            node = ui->layout[node].parent;
        hit->over = node && node == hit->node;
    }
    uint64_t id = hover_under(ui);
    if (id != ui->top)
        ui->stirred = true;
    ui->top = id;
}

/* The widget with sw_s.pointer that a right click or the wheel goes to: the
 * topmost one there, or else the nearest div around it. */
static const struct hit *pointer_target(const sw_ui *ui) {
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

/* Only what makes sense on a window. Its size is the app's width and height. */
static void check_window_style(sw_style s) {
    switch (s.kind) {
    case SW__BUNDLE:
        if (!s.list || s.list[0].kind != SW__BUNDLE_START)
            break; /* apply_style says that it is gone */
        for (int i = 1; i <= s.count; i++)
            check_window_style(s.list[i]);
        break;
    case SW__ARRAY:
        for (int i = 0; s.list && i < s.count; i++)
            check_window_style(s.list[i]);
        break;
    case SW__P:
    case SW__PX:
    case SW__PY:
    case SW__GAP:
    case SW__DIR:
    case SW__JUSTIFY:
    case SW__ITEMS:
    case SW__BG:
    case SW__TEXT:
        break;
    case SW__W:
    case SW__H:
        misuse("sw_app.style", "sw_s.w and sw_s.h aren't for the window; set "
                               "the app's width and height");
        break;
    default:
        misuse("sw_app.style",
               "the window takes only padding, gap, flex_row, justify, items, "
               "bg and text; put other styles on a sw_div in it");
    }
}

static void build_frame(sw_ui *ui) {
    find_over(ui);
    ui->old_views = reverse_views(ui->views);
    ui->old_events = ui->event_count;
    ui->views = NULL;
    ui->has_cache = true;
    if (ui->next_theme) {
        ui->theme = ui->next_theme;
        ui->next_theme = NULL;
    }
    ui->count = 0;
    ui->paint_count = 0;
    ui->arena_used = 0;
    ui->hit_count = 0;
    ui->hit_lookup.next = ui->hit_lookup.scanned = ui->hit_lookup.mask = 0;
    ui->size_lookup.next = ui->size_lookup.scanned = ui->size_lookup.mask = 0;
    ui->debounce_at = 0;
    ui->has_inputs = ui->submitted = false;
    ui->last_field = ui->mark_count = 0;
    ui->previous_editor = ui->editor;
    ui->editor = (struct editor){ 0 };
    ui->site_count = 0;
    if (ui->sites)
        memset(ui->sites, 0, (size_t)ui->site_capacity * sizeof *ui->sites);
    ui->scope[0] = UINT64_C(14695981039346656037);
    ui->depth = 0;
    ui->clip_open = false;
    ui->acted = false;
    ui->clear = false;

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
    if (ui->app->style.kind != SW__END) {
        check_window_style(ui->app->style);
        apply_styles(ui, root, &ui->app->style, 1, "sw_app.style");
    }

#ifdef SWAN_BACKDROP
    ui->input_blocked = false;
#endif
    ui->in_frame = true;
    if (ui->app->draw) {
        ui->app->draw(ui, ui->app->state);
    } else {
        sw_div(ui, sw_s.grow(1), sw_s.items.center, sw_s.justify.center) {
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

    clear_events(ui, ui->old_events);
    ui->key_count = 0;
    ui->held_news = false;
    forget(ui);
    if (ui->focus != ui->editor.id)
        ui->focus = UI_NO_WIDGET;
    layout_measure(ui->layout, ui->count);
}

SMALL void ui_limit(sw_ui *ui) {
    if (ui->max_width && ui->width > ui->max_width)
        ui->width = ui->max_width;
    if (ui->max_height && ui->height > ui->max_height)
        ui->height = ui->max_height;
}

/* Only the first frame determines the requested size. A real configure
 * can still change it, so draw again with the actual bounds for painting. */
void sw__fit(sw_ui *ui) {
    ui_limit(ui);
    if (ui->width && ui->height)
        return;
    build_frame(ui);
    int asked = ui->width;
    if (!ui->width)
        ui->width = (int)ceilf(fminf(ui->layout[0].natural_w, 16384));
    ui_limit(ui);
    arrange(ui);
    ui->width = asked;
    /* The measured tree may differ from the first visible frame. */
    ui->autofocus = 0;
    const struct layout_node *root = &ui->layout[0];
    bool fit_width = !ui->width, fit_height = !ui->height;
    if (fit_width)
        ui->width = (int)ceilf(fminf(root->natural_w, 16384));
    if (fit_height)
        ui->height = (int)ceilf(fminf(root->natural_h, 16384));
    ui_limit(ui);
    if (fit_width)
        ui->fitted_width = ui->width;
    if (fit_height)
        ui->fitted_height = ui->height;
}

/* Letters are a whole number of pixels wide, so text is a little wider or
 * narrower at another scale. If the window still has the width or height that
 * fitted, fit it again, or a label could wrap in a window without room for a
 * second line. The other may differ: compositors have a least size. */
bool sw__fit_again(sw_ui *ui) {
    bool width = ui->fitted_width && ui->width == ui->fitted_width;
    bool height = ui->fitted_height && ui->height == ui->fitted_height;
    int autofocus = ui->autofocus;

    if (!width && !height)
        return false;
    if (width)
        ui->width = 0;
    if (height)
        ui->height = 0;
    sw__fit(ui);
    ui->autofocus = autofocus;
    return true;
}

static uint64_t *pressed_target(sw_ui *ui, int button) {
    return button == UI_LEFT ? &ui->pressed : &ui->side_pressed[button];
}

/* Run the app's draw function and lay out what it asked for. */
static void prepare_frame(sw_ui *ui, uint32_t *pixels, int width, int height) {
    build_frame(ui);
    ui->canvas =
        (struct canvas){ .pixels = pixels, .width = width, .height = height };
    arrange(ui);
    if (ui->autofocus > 0) {
        int id = ui->autofocus;
        const struct node *n = &ui->nodes[id];
        size_t end = strlen(text_at(ui, n->text_at));
        ui->focus = n->identity;
        ui->editor = (struct editor){
            .id = ui->focus, .cursor = end, .anchor = end, .moved = true
        };
        if (n->viewport && !n->many) {
            sw__reveal(ui, id);
            layout_arrange(ui->layout, ui->count, 0, 0, (float)ui->width,
                           (float)ui->height);
        }
    }
    ui->autofocus = -1;
    if (reveal_caret(ui))
        layout_arrange(ui->layout, ui->count, 0, 0, (float)ui->width,
                       (float)ui->height);
    for (struct viewport *v = ui->views; v; v = v->next) {
        if (v->current && v->current_id != v->shown_id) {
            sw__reveal(ui, v->current);
            layout_arrange(ui->layout, ui->count, 0, 0, (float)ui->width,
                           (float)ui->height);
        }
        v->shown_id = v->current_id;
    }
    fit_text(ui);
    keep_sizes(ui);
    if (ui->debug_layout) {
        dump_layout(ui);
    }

    /* Hits must survive even a frame with no painting. */
    bool pressed_present[UI_BUTTONS] = { false };
    for (int id = 1; id < ui->count; id++) {
        if (ui->has_cache) {
            struct node *n = &ui->nodes[id];
            int parent = ui->nodes[ui->layout[id].parent].owner;
            n->owner = n->cached ? id : parent;
            if (n->cached) {
                n->region = intersect(node_rect(ui, id),
                                      (struct rect){ 0, 0, width, height });
                if (parent) {
                    n->region = intersect(n->region, ui->nodes[parent].region);
                }
            }
        }
#ifdef SWAN_BACKDROP
        if (ui->input_blocked)
            continue;
#endif
        bool on = !ui->nodes[id].disabled;
        bool takes = on && (ui->nodes[id].kind == K_INPUT ||
                            ui->nodes[id].pointer_count);
        if (ui->nodes[id].hidden || (!takes && !(on && ui->nodes[id].hovers) &&
                                     ui->nodes[id].title_at == NO_TEXT)) {
            continue;
        }
        const struct layout_node *l = &ui->layout[id];
        for (int b = 0; b < UI_BUTTONS; b++)
            if (ui->nodes[id].identity == *pressed_target(ui, b))
                pressed_present[b] = true;
        reserve((void **)&ui->hits, &ui->hit_capacity, ui->hit_count + 1,
                sizeof *ui->hits);
        struct hit *hit = &ui->hits[ui->hit_count++];
        *hit = (struct hit){ .node = id,
                             .id = ui->nodes[id].identity,
                             .x = l->x,
                             .y = l->y,
                             .w = l->width,
                             .h = l->height,
                             .takes = takes,
                             .pointer = takes && ui->nodes[id].asks_all,
                             .follows = takes && ui->nodes[id].asks_all &&
                                        (ui->nodes[id].kind == K_SPACE ||
                                         ui->nodes[id].kind == K_CUSTOM),
                             .drags = ui->nodes[id].pointer_count > 0,
                             .told = ui->nodes[id].told };
        if (ui->nodes[id].kind == K_INPUT)
            input_hit(ui, id, hit);
    }
    for (int b = 0; b < UI_BUTTONS; b++) {
        if (!pressed_present[b]) {
            *pressed_target(ui, b) = UI_NO_WIDGET;
            ui->drag[b] = (struct pointer_drag){ 0 };
        }
        ui->drag[b].dx = ui->drag[b].dy = 0;
    }

    /* A click on a widget that no longer exists is dropped. */
    ui->released = ui->let_go = UI_NO_WIDGET;
    ui->side_clicked[UI_RIGHT] = ui->side_clicked[UI_MIDDLE] = UI_NO_WIDGET;
    ui->wheel_on = UI_NO_WIDGET;
    ui->side_let_go[UI_RIGHT] = ui->side_let_go[UI_MIDDLE] = UI_NO_WIDGET;
    ui->wheel_x = ui->wheel_y = 0;
    ui->double_clicked = ui->clicked_mods = false;
    ui->stirred = false;
    reserve((void **)&ui->last_hits, &ui->last_hit_capacity, ui->hit_count,
            sizeof *ui->last_hits);
    if (ui->hit_count) {
        memcpy(ui->last_hits, ui->hits,
               sizeof *ui->hits * (size_t)ui->hit_count);
    }
    ui->last_hit_count = ui->hit_count;

    /* Something else is under the pointer, though it didn't move: a list
     * scrolled, or the app drew something new. */
#ifdef SWAN_BACKDROP
    if (ui->input_blocked)
        return;
#endif
    if (hover_under(ui) != ui->top)
        ui->acted = true;
}

/* The nearest widget around the mouse that has a sw_s.title. */
static int find_titled(const sw_ui *ui) {
    int hit, id;

#ifdef SWAN_BACKDROP
    if (ui->input_blocked)
        return 0;
#endif
    if (!ui->pointer_inside || ui->pressed || ui->drag_view)
        return 0;
    id = node_at(ui, (float)ui->pointer_x, (float)ui->pointer_y, &hit);
    while (id > 0 && ui->nodes[id].title_at == NO_TEXT)
        id = ui->layout[id].parent;
    return id > 0 ? id : 0;
}

/* In buffer pixels, on top of everything else. */
static void paint_node_title(sw_ui *ui) {
    enum { PX = 12, MOST = 320, EDGE = 4 };
    const char *text = text_at(ui, ui->nodes[ui->titled].title_at);
    struct rect at = node_rect(ui, ui->titled);
    int edge = iround(scaled(ui, EDGE)), pad = iround(scaled(ui, 8));
    int most = iround(scaled(ui, MOST)), lines = 0, wide = 0;
    int across = ui->canvas.width, down = ui->canvas.height;

    if (most > across - 2 * edge)
        most = across - 2 * edge;
    sw__text_size(ui, PX);
    struct tiny_font_metrics m = tiny_font_metrics(ui->font);
    int height = m.ascender - m.descender;
    for (const char *p = text; p; lines++) {
        int w = canvas_next_line(ui->font, &p, most - 2 * pad, 8).width;
        wide = w > wide ? w : wide;
    }
    struct rect box = { .w = wide + 2 * pad, .h = lines * height + 2 * edge };
    box.x = at.x + (at.w - box.w) / 2;
    if (box.x > across - edge - box.w)
        box.x = across - edge - box.w;
    box.x = box.x > edge ? box.x : edge;
    box.y = at.y - edge - box.h;
    if (box.y < edge) {
        box.y = at.y + at.h + edge;
        if (box.y > down - edge - box.h)
            box.y = down - edge - box.h;
        box.y = box.y > 0 ? box.y : 0;
    }
    /* With an edge, as it may be over something of its own colour. */
    uint32_t bg = ui->theme->colors[SW_NEUTRAL];
    uint32_t on = ui->theme->colors[SW_NEUTRAL_CONTENT];
    float round = scaled(ui, fminf(6, (float)ui->theme->radius));
    int line_w = iround(scaled(ui, 1));
    canvas_fill_rounded(&ui->canvas, box, round, sw_mix(bg, on, 0.25f));
    struct rect inside = { box.x + line_w, box.y + line_w, box.w - 2 * line_w,
                           box.h - 2 * line_w };
    canvas_fill_rounded(&ui->canvas, inside, fmaxf(0, round - (float)line_w),
                        bg);
    int y = box.y + edge;
    for (const char *p = text; p; y += height) {
        struct text_line line =
            canvas_next_line(ui->font, &p, most - 2 * pad, 8);
        char *end = ui->arena + (line.end - ui->arena), saved = *end;
        *end = 0;
        canvas_text(&ui->canvas, ui->font, box.x + pad, y + m.ascender,
                    line.start, false, on);
        *end = saved;
    }
}

static void paint_frame(sw_ui *ui, struct frame_cache *cache) {
    int width = ui->canvas.width, height = ui->canvas.height;

    /* Here, as a frame may be prepared more than once. */
    if (ui->update_surfaces)
        ui->update_surfaces(ui, false);
    ui->titled = find_titled(ui);
    if (cache) {
        prepare_damage(ui, cache);
    }
    for (int i = 0; i < (cache ? cache->damage_count : 1); i++) {
        if (cache) {
            struct rect r = cache->damage[i];
            ui->canvas.limited = r.w != width || r.h != height;
            ui->canvas.limit = r;
        }
        canvas_clear(&ui->canvas,
                     ui->clear ? 0 : ui->theme->colors[SW_BASE_100]);
        paint_all(ui);
        if (ui->titled)
            paint_node_title(ui);
    }
    ui->canvas.limited = false;
}

void ui_render_cached(sw_ui *ui, uint32_t *pixels, int width, int height,
                      struct frame_cache *cache) {
    prepare_frame(ui, pixels, width, height);
    paint_frame(ui, cache);
}

void ui_settle(sw_ui *ui, uint32_t *pixels, int width, int height) {
    int tries = 4; /* then leave it to the next frame */

    do {
        prepare_frame(ui, pixels, width, height);
    } while (ui->acted && --tries > 0);
}

void ui_render_settled(sw_ui *ui, uint32_t *pixels, int width, int height,
                       struct frame_cache *cache) {
    ui_settle(ui, pixels, width, height);
    paint_frame(ui, cache);
}

bool ui_see_through(const sw_ui *ui) {
    return ui->clear || ui->theme->colors[SW_BASE_100] >> 24 < 255;
}

/* The first logical pixel with its middle at or after buffer pixel v, or
 * beyond it. v isn't negative. */
SMALL static int first_middle(const sw_ui *ui, int v) {
    int scale = (int)ui->scale120;
    return (240 * v + scale - 1) / (2 * scale);
}

/* Add r, unless a rectangle from this frame's first one on has it already, as
 * with most of what is inside a panel. */
SMALL static void add_shape(sw_ui *ui, struct rect r, int first) {
    for (int i = first; i < ui->shape_count; i++) {
        struct rect *old = &ui->shape[i];
        struct rect both = intersect(*old, r);
        if (both.w == r.w && both.h == r.h)
            return;
        if (old->x == r.x && old->w == r.w && old->y + old->h == r.y) {
            old->h += r.h;
            return;
        }
    }
    reserve((void **)&ui->shape, &ui->shape_capacity, ui->shape_count + 1,
            sizeof *ui->shape);
    ui->shape[ui->shape_count++] = r;
}

/* Add the part of r that is inside in and clip, a P_CLIP_BEGIN or NULL: one
 * rectangle, but for each row of its round corners. Regions are in logical
 * pixels, so one of those counts if the shape is painted at its middle. */
SMALL static void add_rows(sw_ui *ui, struct rect r, struct corners corners,
                           struct rect in, const struct paint *clip,
                           int first) {
    struct rect c = clip ? custom_rect(ui, clip) : in;
    struct corners round = canvas_fit(
        c, canvas_corners(clip ? scaled(ui, (float)clip->radius) : 0));

    in = intersect(in, c);
    int end = first_middle(ui, in.y + in.h);
    for (int y = first_middle(ui, in.y); y < end; y++) {
        int row = (2 * y + 1) * (int)ui->scale120 / 240;
        struct rect a =
            intersect(canvas_row(r, corners, row), canvas_row(c, round, row));
        a = intersect(a, in);
        int left = first_middle(ui, a.x);
        int right = first_middle(ui, a.x + a.w);
        if (left < right)
            add_shape(ui,
                      (struct rect){ left, y + ui->host.top, right - left, 1 },
                      first);
    }
}

/* Is this step of painting a shape that takes the mouse, and which? Boxes that
 * are filled, and widgets that have a use for the mouse. */
SMALL static bool shape_of(const sw_ui *ui, const struct paint *p,
                           struct rect *r, struct corners *corners) {
    const struct node *n = &ui->nodes[p->node];
    float radius = (float)ui->theme->radius;

    if (n->hidden)
        return false;
    if (p->type == P_FILL || p->type == P_BORDER) {
        *r = custom_rect(ui, p);
        *corners = canvas_fit(*r, canvas_corners(scaled(ui, (float)p->radius)));
        return (p->argb | p->line) >> 24;
    }
    /* The text of a sw_textarea is as tall as it needs; its field counts. */
    if (p->type != P_NODE || !p->node || n->many)
        return false;
    const struct layout_scroll *scroll = ui->layout[p->node].scroll;
    bool field = n->field || n->kind == K_INPUT;
    bool control = n->kind == K_SPACE && n->id;
    *r = node_rect(ui, p->node);
    *corners = node_corners(
        ui, n, *r,
        control || (field && n->variant != VARIANT_GHOST) ? radius : 0);
    return field || n->fills || n->pointer_count || n->hovers ||
           n->title_at != NO_TEXT || (n->has_bg && n->kind != K_CUSTOM) ||
           (scroll && scroll->max > 0);
}

SMALL bool ui_shape(sw_ui *ui) {
    int old = ui->shape_count;
    bool was = ui->shaped;
    const struct paint *clip = NULL;
    struct rect window = { 0, 0, ui->canvas.width, ui->canvas.height };

    ui->shaped = ui->clear;
    if (!ui->clear) {
        ui->shape_count = 0;
        return was;
    }
    /* After the last frame's, to compare them. */
    if (ui->host.top)
        add_shape(ui, (struct rect){ 0, 0, ui->width, ui->host.top }, old);
    for (int i = 0; i < ui->paint_count; i++) {
        const struct paint *p = &ui->paint[i];
        struct corners corners;
        struct rect r;
        if (p->type == P_CLIP_BEGIN)
            clip = p;
        else if (p->type == P_CLIP_END)
            clip = NULL;
        else if (shape_of(ui, p, &r, &corners))
            add_rows(ui, r, corners,
                     intersect(in_sight(ui, p->node, r), window), clip, old);
    }
    int count = ui->shape_count - old;
    bool same = was && count == old;
    for (int i = 0; i < count; i++) {
        same = same &&
               !memcmp(&ui->shape[i], &ui->shape[old + i], sizeof *ui->shape);
        ui->shape[i] = ui->shape[old + i];
    }
    ui->shape_count = count;
    return !same;
}

/* The text that this step of painting shows, or NULL. */
static const char *painted_text(const sw_ui *ui, const struct paint *p) {
    const struct node *n = &ui->nodes[p->node];

    if (p->type == P_TEXT || p->type == P_TEXT_IN)
        return text_at(ui, p->text_at);
    if (p->type == P_NODE && n->kind == K_LABEL)
        return text_at(ui, n->text_at);
    return NULL;
}

bool ui_find_text(const sw_ui *ui, const char *text, bool clicks, float *x,
                  float *y) {
    for (int i = 0; i < ui->paint_count; i++) {
        const struct paint *p = &ui->paint[i];
        const struct layout_node *l = &ui->layout[p->node];
        const char *here = painted_text(ui, p);
        if (!here || strcmp(here, text) != 0 || ui->nodes[p->node].hidden)
            continue;
        bool part = p->type == P_TEXT_IN;
        *x = part ? l->x + (float)p->r.x + (float)p->r.w / 2
                  : l->x + l->width / 2;
        *y = part ? l->y + (float)p->r.y + (float)p->r.h / 2
                  : l->y + l->height / 2;
        if (clicks ? ui_widget_at(ui, (int)*x, (int)*y) != 0
                   : in_views(ui, p->node, *x, *y))
            return true;
    }
    return false;
}

/* Is this a line of the app? A component's is in its own file, or in swan.c
 * together with this one. */
static bool is_app_line(const char *site) {
    static const char components[] = "src/components/";
    return site && *site &&
           strncmp(site, components, sizeof components - 1) != 0 &&
           strncmp(site, __FILE__, sizeof __FILE__ - 1) != 0;
}

/* The app's line that made this node, or NULL. A label has none of its own, so
 * it gets that of the div around it. */
static const char *app_line(const sw_ui *ui, int id) {
    while (id > 0 && !is_app_line(ui->nodes[id].site))
        id = ui->layout[id].parent;
    return id > 0 ? ui->nodes[id].site : NULL;
}

/* "src/bar.c:12: " and the text that is there, as far as they are known. */
static void report_place(const sw_ui *ui, int id) {
    const struct layout_node *l = &ui->layout[id];
    const char *text = NULL, *line = app_line(ui, id);

    fprintf(stderr, "swan: ");
    if (line)
        fprintf(stderr, "%s: ", line);
    for (int i = 0; i < ui->paint_count && !text; i++)
        if (ui->paint[i].node == id)
            text = painted_text(ui, &ui->paint[i]);
    if (text && *text)
        fprintf(stderr, "\"%.40s\"", text);
    else
        fprintf(stderr, "a %s of %d x %d",
                ui->nodes[id].kind == K_INPUT ? "text field"
                                              : kind_names[ui->nodes[id].kind],
                iround(l->width), iround(l->height));
}

/* Only the first in each div, as the others are pushed out by the same. What
 * is in a scrolling div may be above or below it, and what is absolute is where
 * the app put it. */
static bool report_outside(sw_ui *ui, int id) {
    static const char *const sides[] = { "left", "top", "right", "bottom" };
    const struct layout_node *l = &ui->layout[id], *p;
    struct node *parent = &ui->nodes[l->parent];

    p = &ui->layout[l->parent];
    if (l->absolute || parent->crowded || l->width <= 0 || l->height <= 0)
        return false;
    const float out[] = {
        p->x - l->x,
        p->scroll ? 0 : p->y - l->y,
        l->x + l->width - p->x - p->width,
        p->scroll ? 0 : l->y + l->height - p->y - p->height,
    };
    for (int side = 0; side < 4; side++) {
        if (out[side] < 1)
            continue;
        report_place(ui, id);
        fprintf(stderr, " is %g px past the %s of the %s\n",
                (double)ceilf(out[side]), sides[side],
                l->parent ? "div around it" : "window");
        parent->crowded = true;
        return true;
    }
    return false;
}

/* Returns how many it found. */
int ui_report_overflow(sw_ui *ui) {
    int found = 0;

    for (int id = 1; id < ui->count; id++) {
        if (!ui->nodes[id].many)
            found += report_outside(ui, id);
    }
    for (int i = 0; i < ui->paint_count; i++) {
        const struct paint *p = &ui->paint[i];
        const struct layout_node *l = &ui->layout[p->node];
        if (p->type != P_TEXT_IN || l->width <= 0 || l->height <= 0)
            continue;
        const char *text = text_at(ui, p->text_at);
        float w = text_width(ui, text, p->px, p->bold);
        float x = (float)p->r.x, spare = (float)p->r.w - w;
        x += p->align == ALIGN_RIGHT    ? spare
             : p->align == ALIGN_CENTER ? spare / 2
                                        : 0;
        /* Its first and last letters have a little space beside them. */
        if (x < -1 || x + w > l->width + 1 || l->height + 1 < (float)p->px) {
            report_place(ui, p->node);
            fprintf(stderr,
                    " is cut off: it needs %d x %d px, and has %d x %d\n",
                    (int)ceilf(w), p->px, iround(l->width), iround(l->height));
            found++;
        }
    }
    return found;
}

/* In the order of their nodes. A new frame starts again, and what is left of
 * the last one no longer has the same site. */
static struct ui_note {
    int node;
    const char *site, *role;
    char state[24];
} *notes;
static int note_count, note_capacity;

void ui_note(sw_ui *ui, int node, const char *role, const char *state) {
    if (node <= 0 || node >= ui->count)
        return;
    while (note_count && notes[note_count - 1].node >= node)
        note_count--;
    reserve((void **)&notes, &note_capacity, note_count + 1, sizeof *notes);
    struct ui_note *note = &notes[note_count++];
    *note = (struct ui_note){ node, ui->nodes[node].site, role, "" };
    snprintf(note->state, sizeof note->state, "%s", state);
}

static struct ui_item item_of(const sw_ui *ui, int id, const char *role,
                              const char *text) {
    const struct node *n = &ui->nodes[id];
    /* A sw_textarea is as large as the div that scrolls it. */
    int at = n->many ? ui->layout[id].parent : id;
    const struct layout_node *l = &ui->layout[at];
    struct rect box = { iround(l->x), iround(l->y), iround(l->width),
                        iround(l->height) };

    return (struct ui_item){
        .node = id,
        .role = role,
        .text = text,
        .state = "",
        .site = app_line(ui, id),
        .box = box,
        .shown = shown_part(ui, &ui->nodes[at], box),
        .disabled = n->disabled,
        .focused = n->kind == K_INPUT && ui->focus == n->identity,
    };
}

void ui_items(sw_ui *ui, bool (*found)(void *, const struct ui_item *),
              void *data) {
    int note = 0;

    for (int id = 1; id < ui->count; id++) {
        const struct node *n = &ui->nodes[id];
        const struct ui_note *known = NULL;
        bool takes = n->pointer_count > 0 && !n->many && !n->field;
        const char *text = NULL;

        while (note < note_count && notes[note].node < id)
            note++;
        if (note < note_count && notes[note].node == id &&
            notes[note].site == n->site)
            known = &notes[note];
        if (n->hidden)
            continue;
        if (n->kind == K_INPUT) {
            struct ui_item item =
                item_of(ui, id, n->many ? "textarea" : "input",
                        text_at(ui, n->text_at));
            if (found(data, &item))
                return;
            continue;
        }
        /* Texts drawn beside each other are items of their own, but a control
         * is one. */
        for (int i = 0; i < ui->paint_count; i++) {
            if (ui->paint[i].node != id)
                continue;
            const char *here = painted_text(ui, &ui->paint[i]);
            if (!here || !*here)
                continue;
            text = here;
            if (known || takes)
                break;
            struct ui_item item =
                item_of(ui, id, n->kind == K_LABEL ? "label" : "text", here);
            if (found(data, &item))
                return;
        }
        if (!known && !takes)
            continue;
        if (!text && n->title_at != NO_TEXT)
            text = text_at(ui, n->title_at);
        struct ui_item item =
            item_of(ui, id, known ? known->role : kind_names[n->kind],
                    text ? text : "");
        /* A range has only its value. */
        if (known && !text && *known->state >= '0' && *known->state <= '9')
            item.text = known->state;
        else if (known)
            item.state = known->state;
        if (found(data, &item))
            return;
    }
}

uint64_t ui_widget_at(const sw_ui *ui, int x, int y) {
    int hit, node = node_at(ui, (float)x, (float)y, &hit);

    if (hit >= 0)
        return ui->last_hits[hit].id;
    /* A panel keeps the pointer from what it covers, but not from the div
     * it is in, as an event bubbles in a browser. */
    for (int i = ui->last_hit_count - 1; node > 0 && i >= 0; i--) {
        const struct hit *h = &ui->last_hits[i];
        if (h->takes && h->node < node && inside(ui, node, h->node))
            return h->id;
    }
    return UI_NO_WIDGET;
}

uint64_t ui_hover_at(const sw_ui *ui, int x, int y) {
    int hit, node = node_at(ui, (float)x, (float)y, &hit);

    for (int i = ui->last_hit_count - 1; node > 0 && i >= 0; i--) {
        const struct hit *h = &ui->last_hits[i];
        if (h->node <= node && inside(ui, node, h->node))
            return h->id;
    }
    return UI_NO_WIDGET;
}

static void keep_mods(sw_ui *ui) {
    ui->click_mods = ui->mods;
    ui->clicked_mods = true;
    ui->stirred = true;
}

static void start_press(sw_ui *ui, int button) {
    ui->drag[button] =
        (struct pointer_drag){ .x = ui->exact_x, .y = ui->exact_y };
    ui->stirred = true;
}

void ui_press(sw_ui *ui, uint64_t id) {
    ui->pressed = id;
    start_press(ui, UI_LEFT);
}

void ui_release(sw_ui *ui, uint64_t id, uint32_t ms) {
    enum { DOUBLE_CLICK_MS = 400 };

    if (id != UI_NO_WIDGET && id == ui->pressed) {
        ui->released = id;
        ui->double_clicked = id == ui->click_id && !ui->drag[UI_LEFT].dragged &&
                             ms - ui->click_time <= DOUBLE_CLICK_MS;
        /* A third click starts again. */
        ui->click_id =
            ui->double_clicked || ui->drag[UI_LEFT].dragged ? UI_NO_WIDGET : id;
        ui->click_time = ms;
    }
    ui->let_go = ui->pressed;
    ui->pressed = UI_NO_WIDGET;
    keep_mods(ui);
}

bool ui_move(sw_ui *ui, float x, float y) {
    enum { SHAKE = 4 }; /* a click may move this far */
    float dx = x - ui->exact_x, dy = y - ui->exact_y;

    ui->exact_x = x;
    ui->exact_y = y;
    ui->pointer_x = (int)floorf(x);
    ui->pointer_y = (int)floorf(y);
    if (dx == 0 && dy == 0)
        return false;
    bool held = false, draw = false;
    for (int b = 0; b < UI_BUTTONS; b++) {
        uint64_t id = *pressed_target(ui, b);
        if (!id)
            continue;
        held = true;
        struct pointer_drag *drag = &ui->drag[b];
        drag->dx += dx;
        drag->dy += dy;
        if (fabsf(x - drag->x) > SHAKE || fabsf(y - drag->y) > SHAKE)
            drag->dragged = true;
        for (int i = 0; !draw && i < ui->last_hit_count; i++)
            if (ui->last_hits[i].id == id)
                draw = ui->last_hits[i].drags;
    }
    if (!held) {
        const struct hit *hit = pointer_target(ui);
        draw = hit && hit->follows;
    }
    if (draw)
        ui->stirred = true;
    return draw;
}

bool ui_side_button(sw_ui *ui, int button, bool pressed) {
    const struct hit *hit = pointer_target(ui);
    uint64_t id = hit ? hit->id : UI_NO_WIDGET;
    uint64_t held = ui->side_pressed[button];

    if (pressed) {
        ui->side_pressed[button] = id;
        if (id)
            start_press(ui, button);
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
static bool scrolls(const sw_ui *ui, int node) {
    for (int v = node; v; v = ui->nodes[v].viewport) {
        if (ui->layout[v].scroll && ui->layout[v].scroll->max > 0)
            return true;
    }
    return false;
}

bool ui_wheel(sw_ui *ui, float x, float y) {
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

bool ui_mods(sw_ui *ui, unsigned mods) {
    bool changed = mods != ui->mods;

    ui->mods = mods;
    if (!changed || !pointer_target(ui))
        return false;
    ui->stirred = true;
    return true;
}

void ui_leave(sw_ui *ui) {
    ui->pointer_inside = false;
    ui->drag_view = 0;
    ui->pressed = UI_NO_WIDGET;
    ui->side_pressed[UI_RIGHT] = ui->side_pressed[UI_MIDDLE] = UI_NO_WIDGET;
    ui->stirred = true;
}

void ui_set_scale(sw_ui *ui, unsigned scale120) {
    ui->scale120 = scale120;
}

bool ui_open(sw_ui *ui, const sw_app *app, struct ui_shared *shared) {
    const char *env = getenv("SWAN_THEME");
    const char *debug = getenv("SWAN_DEBUG");

    *ui = (sw_ui){ .shared = shared,
                   .app = app,
                   .width = app->width,
                   .height = app->height,
                   .max_width = app->max_width,
                   .max_height = app->max_height,
                   .scale120 = 120,
                   .pressed = UI_NO_WIDGET,
                   .released = UI_NO_WIDGET,
                   .system.fd = -1,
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
                    "swan: SWAN_THEME=%s isn't a theme; use one of: %s\n", env,
                    theme_names());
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
        struct system_theme *system = shared ? &shared->system : &ui->system;
        system_theme_open(system);
        ui->theme = &system->theme;
    }

    ui->font = tiny_font_open(font_default_data, font_default_size);
    if (!ui->font || !tiny_font_set_size(ui->font, TEXT_PX * 64)) {
        fprintf(
            stderr,
            "swan: the built-in font is missing or corrupt; rebuild swan\n");
        return false;
    }
    return true;
}

void ui_free(sw_ui *ui) {
    if (ui->update_surfaces)
        ui->update_surfaces(ui, true);
    system_theme_close(&ui->system);
    tiny_font_close(ui->font);
    free_views(ui->views);
    free(ui->layout);
    free(ui->nodes);
    free(ui->paint);
    free(ui->arena);
    clear_events(ui, ui->event_count);
    free(ui->events);
    free(ui->marks);
    ui_free_fields(ui);
    free(ui->sites);
    free(ui->hits);
    free(ui->hit_lookup.slots);
    free(ui->size_lookup.slots);
    free(ui->last_hits);
    free(ui->sizes);
    free(ui->shape);
    for (int i = 0; i < ui->memory_count; i++)
        release_memory(ui, ui->memory[i].bytes);
    free(ui->memory);
}
