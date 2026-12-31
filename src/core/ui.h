/* Internal: the frame. draw builds a tree of nodes; then swan lays it out and
 * paints it into a canvas. No Wayland here (swan.c owns the window), so tests
 * can render whole apps into memory. */
#ifndef SWAN_UI_H
#define SWAN_UI_H

#include "canvas.h"
#include "layout.h"
#include "swan.h"
#include "tiny-font.h"
#include <stddef.h>

enum { UI_NO_WIDGET = 0, UI_MAX_DEPTH = 64 };

struct node;  /* what to paint for a node, alongside its layout_node */
struct paint; /* one step of painting: a node, or a custom drawing call */

/* A clickable area from the last frame, for hit testing. */
struct hit {
    int node;
    uint64_t id;
    float x, y, w, h;
    float advance, inset; /* advance > 0 for editable text */
    /* A sw_textarea: the height of a line, where the first starts, and in
     * buffer pixels how wide they are. page is how many lines are shown. */
    bool many, indents;
    int tab;
    float line, top;
    int room, page;
    unsigned char text_px;
    bool takes;      /* the mouse; false if it only has sw_s.hover */
    bool pointer;    /* has sw_s.pointer */
    bool drags;      /* needs a frame when dragged */
    bool follows;    /* and when the pointer moves over it: a drawing */
    bool over, told; /* set for the next frame; what it was last told */
};

/* Each retained pixel buffer has its own history. */
enum { MAX_DAMAGE = 32 };
struct frame_cache {
    struct snapshot *nodes;
    int count, capacity;
    unsigned scale;
    int width, height;
    sw_theme theme;
    struct rect damage[MAX_DAMAGE];
    int damage_count;
    bool title; /* sw_s.title was shown */
};

enum edit_op {
    EDIT_INSERT,
    EDIT_BACKSPACE,
    EDIT_DELETE,
    EDIT_LEFT,
    EDIT_RIGHT,
    EDIT_UP,
    EDIT_DOWN,
    EDIT_HOME,
    EDIT_END,
    EDIT_ALL,
    EDIT_POINT,
    EDIT_COPY,
    EDIT_CUT,
    EDIT_TAB,
    EDIT_UNDO,
    EDIT_REDO,
    EDIT_SELECT,
    EDIT_SUBMIT
};
struct edit_event {
    uint64_t target;
    enum edit_op op;
    bool shift;
    /* With Ctrl: by a word, to an end of the whole text, or submit from a
     * sw_textarea. With up and down, a page. */
    bool far;
    int column, line; /* EDIT_POINT */
    size_t from, to;  /* EDIT_SELECT */
    uint32_t serial;
    char text[8];
    char *paste; /* owned by the queue until the next draw */
    bool typed;  /* undo paste as if it had been typed */
};
struct editor {
    uint64_t id;
    size_t cursor, anchor;
    int scroll;
    int goal;   /* the column that up and down aim for, plus 1; or 0 */
    bool moved; /* so bring the caret into view */
};

/* What was at a place in the text, and what replaced it. */
struct change {
    size_t at, old_len, new_len;
    size_t cursor, anchor; /* before it */
    char *old, *new;
    bool typed; /* so more typing can join it */
};
/* What outlives the focus: the caret, and what can be undone. */
struct field {
    uint64_t id;
    unsigned used;
    struct editor editor;
    struct change *changes;
    int count, capacity;
    int at; /* changes from here on are undone */
    size_t bytes;
    uint64_t hash; /* of the text after the last change */
    /* What sw_input_select asked for in the last frame, if it did. */
    bool asked;
    size_t from, to;
};
/* A colour for part of a sw_textarea. */
struct mark {
    size_t from, to;
    uint32_t argb;
};
struct key {
    unsigned mods;
    char name[12];
};
/* A key that is down, by its code: Shift can change the name it goes up with.
 */
struct held_key {
    unsigned code;
    char name[12];
};

/* What a child surface needs from the window. Its code is linked only by apps
 * that call sw_surface_with. Empty in screenshots. */
struct surface_host {
    struct wl_surface *parent;
    int top;
};

/* The desktop's theme, which apps without one of their own follow. */
struct theme_watch {
    int folder, theme;
    char missing[256]; /* next component if watching an ancestor */
};
struct system_theme {
    struct theme_watch watches[3];
    sw_theme theme;
    char name[64];
    int fd;     /* readable when it may have changed; -1 if it isn't watched */
    int source; /* where it is from, or -1 for the default */
};

/* What belongs to the app, and is the same for all its windows. There is no
 * connection in screenshots. */
struct ui_shared {
    struct wl_display *display;
    struct wl_registry *registry;
    uint32_t subcompositor_name;
    struct wl_compositor *compositor;
    struct wp_viewporter *viewporter;
    /* Workspaces and the active window (desktop.c), linked and set up only
     * if the app asks for them. */
    struct desktop *desktop;
    void (*close_desktop)(struct ui_shared *);
    void (*changed)(void *app); /* they did, so draw again */
    void *app;
    /* The app's clock, from its first frame. */
    bool clock_started;
    double clock_start;
    struct system_theme system;
};

/* Sequential by default. Index previous entries only after a frame's
 * worth of searching out of order. */
struct lookup {
    int next, scanned;
    int *slots, capacity, mask;
};

struct image_store; /* the pictures that sw_img shows (img.c) */

enum { UI_RIGHT, UI_MIDDLE, UI_LEFT, UI_BUTTONS };

struct pointer_drag {
    float x, y;   /* where the button went down */
    float dx, dy; /* movement since the last frame */
    bool dragged;
};

struct sw_ui {
    struct ui_shared *shared; /* NULL in tests */
    struct surface_host host;
    struct surface_pool *surfaces;
    /* Run before each frame is painted, with its layout done, and to close
     * down. Set by sw_surface_with and sw_img, so other apps don't link what is
     * behind them. An app with both has a chain: each calls the one that was
     * there before it. */
    void (*update_surfaces)(sw_ui *, bool closing);
    bool surface_lost; /* one couldn't be shown again, so draw */
    float time; /* by the app's clock; the window sets it before each frame */
    const sw_app *app;
    const char *name;
    const sw_theme *theme;
    const sw_theme *next_theme; /* from sw_set_theme */
    struct system_theme system; /* used instead of shared's without one */
    struct tiny_font *font;
    unsigned scale120;               /* 120 is 1x, 180 is 1.5x */
    int width, height;               /* the window, in logical pixels */
    int max_width, max_height;       /* the most it can be, or 0 */
    int fitted_width, fitted_height; /* from sw__fit; 0 if the app chose */
    bool clear;                      /* the window has sw_s.bg.transparent */
    /* Then where it takes the mouse, in logical pixels, with the title
     * bar's height added. shaped: the compositor has been told of one,
     * for the surface that is open. */
    bool shaped;
    struct rect *shape;
    int shape_count, shape_capacity;

    /* Input, set by the window. */
    bool pointer_inside;
    int pointer_x, pointer_y;
    uint64_t pressed; /* widget the left button went down on, or UI_NO_WIDGET */
    uint64_t
        released;    /* widget clicked since the last frame, or UI_NO_WIDGET */
    uint64_t let_go; /* the same, but let go anywhere: a drag's last frame */
    uint64_t top;    /* from ui_hover_at in the last frame */
    bool stirred;    /* the pointer did something since the last frame */
    float exact_x, exact_y; /* the pointer, with its fraction */
    /* Right and middle: as pressed, released and let_go. */
    uint64_t side_pressed[2], side_clicked[2], side_let_go[2];
    uint64_t click_id; /* the last click, to tell a double one */
    uint32_t click_time;
    struct pointer_drag drag[UI_BUTTONS];
    bool double_clicked;
    uint64_t wheel_on;
    float wheel_x, wheel_y; /* notches turned over wheel_on */
    bool wants_mods;     /* sw_s.pointer is in use, so Shift and such matter */
    unsigned mods;       /* UI_SHIFT and so on, held now */
    unsigned click_mods; /* and at a click or a turn of the wheel, */
    bool clicked_mods;   /* if there was one since the last frame */

    /* Scroll positions survive rebuilding the node array by identity. */
    struct viewport *views, *old_views;
    uint64_t drag_view;
    float drag_inset;

    int64_t frame_ms;    /* monotonic clock at the start of the frame */
    int64_t debounce_at; /* earliest pending sw_input change, 0 if none */
    uint64_t focus;
    int autofocus; /* 0 waiting, positive node index, -1 after first paint */
    struct editor editor, previous_editor;
    struct field fields[16]; /* the ones used last */
    unsigned field_clock;
    int last_field; /* the node of the most recent one, or 0 */
    struct mark *marks;
    int mark_count, mark_capacity;
    struct key keys[8]; /* pressed since the last frame */
    int key_count;
    bool wants_keys; /* the app has asked for a sw_shortcut */
    struct held_key held[8];
    int held_count;
    bool wants_held; /* and for a sw_key_held */
    bool held_news;  /* one went down or up since the last frame */
    struct edit_event *events;
    int event_count, event_capacity;
    int old_events; /* from before this frame; the rest are for the next */
    bool submitted, caret_hidden, has_inputs;
    bool (*copy_selection)(void *, uint32_t, const char *, size_t);
    void *clipboard;
    uint32_t input_serial; /* the last click or key, for sw_copy; or 0 */

    /* The frame being built. Arrays grow as needed and are reused. */
    bool in_frame;
#ifdef SWAN_BACKDROP
    bool input_blocked;
#endif
    bool has_cache;
    /* Spaces that styles gave another size, as the last frame had them. */
    struct space_size *sizes;
    int size_count, size_capacity;
    struct lookup size_lookup, hit_lookup;
    sw_io *app_io;
    struct ui_task *tasks;
    void (*forget_task)(sw_ui *, void *);
    struct memory *memory; /* sw_state */
    int memory_count, memory_capacity, next_memory;
    int resizes; /* frames in a row that were drawn again for a size */
    int resized_width, resized_height; /* and the window's size then */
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
    int draw_node;  /* node that sw_fill and friends draw relative to */
    int draw_depth; /* depth when draw_node was made */
    bool clip_open;
    int titled;        /* the node whose sw_s.title is shown, or 0 */
    bool debug_layout; /* SWAN_DEBUG=layout prints the tree each frame */
    struct hit *hits, *last_hits;
    int hit_count, last_hit_count, hit_capacity, last_hit_capacity;
    struct image_store *images;
};

bool sw__scroll(sw_ui *ui, float delta);
bool sw__scroll_side(sw_ui *ui, float delta);
bool sw__scroll_press(sw_ui *ui);
bool sw__scroll_drag(sw_ui *ui);
void sw__reveal(sw_ui *ui, int node);

/* The left button came up over id. */
void ui_release(sw_ui *ui, uint64_t id, uint32_t ms);
/* The pointer moved, in logical pixels. Does that need a new frame? */
bool ui_move(sw_ui *ui, float x, float y);
/* Another button went down or up, or the wheel turned: the same question. */
bool ui_side_button(sw_ui *ui, int button, bool pressed);
bool ui_wheel(sw_ui *ui, float x, float y);
enum { UI_SHIFT = 1, UI_CTRL = 2, UI_ALT = 4 };
bool ui_mods(sw_ui *ui, unsigned mods);
/* The left button went down on id. */
void ui_press(sw_ui *ui, uint64_t id);
/* The pointer left the window. */
void ui_leave(sw_ui *ui);
void ui_edit(sw_ui *ui, struct edit_event event);
/* The same, for a field that may not have the focus. */
void ui_queue(sw_ui *ui, uint64_t field, struct edit_event event);
void ui_point(sw_ui *ui, uint64_t id, int x, int y, bool drag);
/* Select up to the pointer, as the left button is held. True if it is past an
 * edge, so that the text goes on scrolling while the pointer is still. */
bool ui_drag_text(sw_ui *ui);
/* Does what has the focus take more than one line? */
bool ui_many_lines(const sw_ui *ui);
/* And does the Tab key indent there? */
bool ui_indents(const sw_ui *ui);
/* Pasted text without control characters, or NULL if nothing is left. For one
 * line, it ends at the first line break. Free it. */
char *ui_clean_paste(const char *text, bool many);
void sw__text_size(sw_ui *ui, int px);
void ui_tab(sw_ui *ui, bool backwards);
void ui_key(sw_ui *ui, unsigned mods, const char *name);
/* The key in "ctrl+shift+f" and its modifiers, or NULL if there is none. */
const char *ui_read_key(const char *keys, unsigned *mods);
/* A key went down, or up if name is NULL. Code 0 lets go of them all. Does that
 * need a new frame? */
bool ui_hold(sw_ui *ui, unsigned code, const char *name);
/* The caret of a field, if it has had one. */
struct editor *ui_editor(sw_ui *ui, uint64_t id);
void ui_select(sw_ui *ui, uint64_t id, const char *text, size_t start,
               size_t end);
void ui_free_fields(sw_ui *ui);
bool ui_edit_buffer(sw_ui *ui, uint64_t id, char *text, size_t capacity);

/* Pick the theme (SWAN_THEME, the app's, the desktop's) and open the font.
 * Prints why and returns false if it can't. To follow the desktop's theme,
 * ui->theme points into shared. */
bool ui_open(sw_ui *ui, const sw_app *app, struct ui_shared *shared);
/* A ui on its own, as in the tests. */
static inline bool ui_init(sw_ui *ui, const sw_app *app) {
    return ui_open(ui, app, NULL);
}
void sw__fit(sw_ui *ui);
/* Keep the window's size within the app's maximum. */
void ui_limit(sw_ui *ui);
bool sw__fit_again(sw_ui *ui);
struct io_loop;
/* What only sw_run_shot links. */
struct shot_tools {
    /* Do what SWAN_SHOT_INPUT says, then false if it couldn't. */
    bool (*act)(sw_ui *ui, struct io_loop *loop, int ticks, uint32_t *pixels,
                int width, int height, const char *script);
    void (*report)(sw_ui *ui);
};
extern const struct shot_tools sw__shot_tools;
bool sw__shot(sw_ui *ui, struct io_loop *loop, const char *path,
              const struct shot_tools *tools); /* or NULL */
void ui_free(sw_ui *ui);
void ui_set_scale(sw_ui *ui, unsigned scale120);

/* Run draw, lay out and paint into pixels (width x height buffer pixels). */
void ui_render(sw_ui *ui, uint32_t *pixels, int width, int height);

void ui_render_cached(sw_ui *ui, uint32_t *pixels, int width, int height,
                      struct frame_cache *cache);
/* The same, but if a widget acted or got another size, build the frame again
 * first, so that what is painted is never out of date. */
/* What must happen next frame for the drawings that move by themselves. */
enum ui_motion {
    UI_STILL,
    UI_SURFACES_MOVE, /* only show the child surfaces again */
    UI_CANVAS_MOVES,  /* draw the window again */
};
enum ui_motion ui_motion(const sw_ui *ui);
void ui_render_settled(sw_ui *ui, uint32_t *pixels, int width, int height,
                       struct frame_cache *cache);
/* The same, without painting. */
void ui_settle(sw_ui *ui, uint32_t *pixels, int width, int height);

/* Work out ui->shape for the frame just rendered. True if the window must send
 * it, or that there is none any more. */
bool ui_shape(sw_ui *ui);
/* Can what is behind the window show through its background? */
bool ui_see_through(const sw_ui *ui);

/* For screenshots, about the last frame. Where is this text, in the middle? If
 * clicks, it is on something to click. */
bool ui_find_text(const sw_ui *ui, const char *text, bool clicks, float *x,
                  float *y);
/* Print what doesn't fit in what is around it, and text that is cut off. */
int ui_report_overflow(sw_ui *ui);
/* What a control said it is, from shot-controls.c: its node in this frame, its
 * role and its state. Both are copied or stay. */
void ui_note(sw_ui *ui, int node, const char *role, const char *state);
/* A control or a text of its own, for swan agent. */
struct ui_item {
    int node;
    const char *role;       /* such as "button" */
    const char *text;       /* what it says, its value or its title, or "" */
    const char *state;      /* such as "on", or "" */
    const char *site;       /* the app's line, or NULL */
    struct rect box, shown; /* logical pixels; shown is empty out of view */
    bool disabled, focused;
};
/* Each of them in the last frame, in order, until found returns true. */
void ui_items(sw_ui *ui, bool (*found)(void *, const struct ui_item *),
              void *data);

/* The drawing just added goes on a child surface, if it can. */
void sw__default_size(sw_ui *ui, float w, float h); /* it fills its box too */
void sw__surface_node(sw_ui *ui);
/* It changes with time. */
void sw__moving_node(sw_ui *ui);
/* Where a drawing's child surface goes, below the window. */
struct surface_place {
    struct rect box;   /* the drawing, in whole logical pixels */
    struct rect crop;  /* the part to show; empty if none */
    int width, height; /* the whole drawing in physical pixels */
    uint32_t background;
};
typedef bool (*surface_place_fn)(sw_ui *, const struct surface_place *,
                                 const void *, size_t);
void sw__place_surfaces(sw_ui *ui, surface_place_fn place);

/* For img.c. An image is a drawing whose data img.c may change once its place
 * is known. */
struct image_node {
    void (*paint)(const sw_canvas *, const void *, size_t);
    const void *data;
    size_t bytes;
};
int sw__add_image(sw_ui *ui, const struct image_node *image,
                  const sw_style *styles, int count);
/* Do its styles decide both its width and its height? If not, sw__size_image
 * does the rest, given the picture's. */
bool sw__image_is_sized(sw_ui *ui, int id);
void sw__size_image(sw_ui *ui, int id, float w, float h);
struct image_spot {
    int w, h;   /* in physical pixels */
    bool shown; /* some of it is in sight */
    bool has_bg;
};
/* Call place with the data of each image in the frame that has this paint. It
 * returns a number that changes when the image looks different. */
typedef uint32_t (*image_place_fn)(sw_ui *, void *data,
                                   const struct image_spot *spot);
void sw__place_images(sw_ui *ui,
                      void (*paint)(const sw_canvas *, const void *, size_t),
                      image_place_fn place);
/* Paint pixels in r, in the canvas's own pixels. */
void sw__canvas_image(const sw_canvas *canvas, struct rect r,
                      const uint32_t *pixels, struct stretch from);

/* The clickable widget at (x, y) in the last frame, or UI_NO_WIDGET. */
uint64_t ui_widget_at(const sw_ui *ui, int x, int y);
/* The same, but it may be one that only has sw_s.hover. The window looks the
 * same until this changes, if no button is held. */
uint64_t ui_hover_at(const sw_ui *ui, int x, int y);

/* Built-in themes, NULL if name isn't one; and their names for messages. */
const sw_theme *theme_find(const char *name);
const sw_theme *theme_at(int index);
const char *theme_names(void);

/* Read a colors.toml. Unless it is PALETTE_READ, why says what is wrong and
 * theme is left alone. */
enum palette_status { PALETTE_READ, PALETTE_MISSING, PALETTE_BROKEN };
enum palette_status sw__palette_read(sw_theme *theme, const char *path,
                                     char *why, size_t size);
/* WCAG contrast between two opaque colours: 1 (none) to 21. */
float sw__contrast(uint32_t a, uint32_t b);

bool system_theme_changed(const struct system_theme *s, const char *events,
                          size_t len);
void system_theme_open(struct system_theme *s);
void system_theme_close(struct system_theme *s);
/* Read it again. Did it change? Call it between frames, with no read of fd
 * under way, as fd is another one afterwards. */
bool system_theme_reload(struct system_theme *s);

#endif
