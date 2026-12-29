/* Internal: flex-style layout over a flat array of nodes. No drawing and no
 * Wayland, so tests can check the numbers directly.
 *
 * Nodes are stored in the order they were created: a parent always comes
 * before its children. That lets both passes be plain loops: measure walks
 * the array backwards (children before parents), arrange walks it forwards
 * (parents before children). */
#ifndef SWAN_LAYOUT_H
#define SWAN_LAYOUT_H

#include <stdbool.h>

enum { LAYOUT_NONE = -1 };

enum layout_dir { LAYOUT_COL, LAYOUT_ROW };

enum layout_size {
    LAYOUT_AUTO,  /* the natural size: content plus padding */
    LAYOUT_FIXED, /* exactly the given value */
    LAYOUT_FULL,  /* the parent's whole content width or height */
};

/* Justify works along the container's direction, items across it. */
enum layout_align {
    LAYOUT_START,
    LAYOUT_CENTER,
    LAYOUT_END,
    LAYOUT_BETWEEN,  /* justify only */
    LAYOUT_STRETCH,  /* items only */
    LAYOUT_BASELINE, /* items only, and only in a row */
};

enum { LAYOUT_LEFT, LAYOUT_TOP, LAYOUT_RIGHT, LAYOUT_BOTTOM };

enum { SCROLL_GUTTER = 12 };

struct layout_scroll {
    float offset, max;
};

struct layout_node {
    struct layout_scroll *scroll; /* optional vertical viewport */
    int parent, first_child, last_child, next_sibling;
    bool container;
    unsigned char dir, w_mode, h_mode, justify, items;
    int columns; /* above 0, a grid of this many equal columns; dir is unused */
    int col_span, row_span; /* cells of the grid it is in, 0 counting as 1 */
    int col, row; /* where layout_measure put it there; row counts from 0 */
    int rows;     /* of a grid, once measured */
    bool wrap;    /* a row that starts another line when one is full */
    /* The width it got, to measure how tall its lines make it. The caller
     * sets it after a layout_arrange and measures again. 0: one line. */
    float wrap_w;
    bool basis_zero;    /* grow from 0, but not below min_w or min_h (flex-1) */
    bool shrinks;       /* a leaf that gives up width, down to min_w */
    bool shrinks_first; /* and before its siblings give up any */
    float w, h;         /* for LAYOUT_FIXED */
    /* The app's limits on the size. The floors are below 0 without one, and
     * win over the caps, which are INFINITY without one. */
    float floor_w, cap_w, floor_h, cap_h;
    float pad[4];
    /* Out of the flow: placed in its parent's box, over its siblings. pin
     * has a bit, 1 << LAYOUT_LEFT and so on, for each side in inset. */
    bool absolute;
    unsigned char pin;
    float inset[4];
    float gap, grow;
    /* Leaves: set by the caller before layout_measure. Containers: set by
     * layout_measure. Includes padding. */
    float natural_w, natural_h;
    /* The least it can be without its contents spilling out. Set along with
     * the natural size; 0 for a leaf that draws at any size. */
    float min_w, min_h;
    /* From its top to where its first line of text stands, or below 0. Set
     * with the natural size, for containers by layout_measure. */
    float baseline;
    bool settled; /* scratch, while a row or column shares its room */
    /* Result of layout_arrange, in logical pixels from the window's
     * top-left. */
    float x, y, width, height;
};

/* A node with the defaults: a column, auto size, nothing else. */
struct layout_node layout_default(void);

/* Append child as the last child of parent. */
void layout_append(struct layout_node *nodes, int parent, int child);

/* Make child absolute: its parent's children no longer include it. */
void layout_detach(struct layout_node *nodes, int child);

/* A size within the limits of n. */
float layout_limit_w(const struct layout_node *n, float w);
float layout_limit_h(const struct layout_node *n, float h);

/* Natural sizes, children first. */
void layout_measure(struct layout_node *nodes, int count);

/* Give the root (node 0) the rectangle x, y, w, h and place everything. */
void layout_arrange(struct layout_node *nodes, int count, float x, float y,
                    float w, float h);

#endif
