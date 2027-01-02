#define _POSIX_C_SOURCE 200809L
/* Layout and whole-frame tests. No compositor: layout numbers are checked
 * directly, and apps render into memory and are compared against
 * tests/golden like text-test. SWAN_UPDATE_GOLDEN=1 rewrites them. */
#include "golden.h"
#include "swan-host.h"
#include "swan-icons.h"
#include "titlebar.h"
#include "ui.h"
#include <limits.h>
#include <math.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

static int failures;

#define CHECK(condition)                                                       \
    do {                                                                       \
        if (!(condition)) {                                                    \
            fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__,   \
                    #condition);                                               \
            failures++;                                                        \
        }                                                                      \
    } while (0)

#define NEAR(a, b) (fabsf((float)(a) - (float)(b)) < 0.01f)

static void test_styles(void) {
    CHECK(sw_s.w(40).value == 160);
    CHECK(sw_s.h(2 + 1).value == 12);
    CHECK(sw_s.p(2).value == 8);
    CHECK(sw_s.px(1.5).value == 6);
    CHECK(sw_s.py(0.5).value == 2);
    CHECK(sw_s.gap(0).value == 0);
    CHECK(sw_s.w_px(70).value == 70);
    CHECK(sw_s.gap_px(3).value == 3);
    CHECK(sw_s.grow(2).value == 2);
    CHECK(sw_s.min_w(8).value == 32 && sw_s.max_w_px(70).value == 70);
    CHECK(sw_s.rounded_l.xl.value == sw_s.rounded.xl.value);
    CHECK(sw_s.rounded_b.px(3).value == 3);
    CHECK(sw_s.rounded.sm.value == 4);
    CHECK(sw_s.rounded.lg.value == 8);
    CHECK(sw_s.text.xs.value == 12);
    CHECK(sw_s.text.sm.value == 14);
    CHECK(sw_s.text.base.value == 16);
    CHECK(sw_s.text.lg.value == 18);
    CHECK(sw_s.text.xl.value == 20);
    CHECK(sw_s.text._2xl.value == 24);
    CHECK(sw_s.text._3xl.value == 30 && sw_s.text._9xl.value == 128);
}

/* Layout, straight from the numbers in native-c-ui-layout-plan.md. */

static int add(struct layout_node *nodes, int *count, int parent, float w,
               float h) {
    int id = (*count)++;
    nodes[id] = layout_default();
    nodes[id].natural_w = nodes[id].min_w = w;
    nodes[id].natural_h = nodes[id].min_h = h;
    if (parent >= 0) {
        layout_append(nodes, parent, id);
    }
    return id;
}

static int add_box(struct layout_node *nodes, int *count, int parent,
                   unsigned char dir) {
    int id = add(nodes, count, parent, 0, 0);
    nodes[id].container = true;
    nodes[id].dir = dir;
    return id;
}

static void lay_out(struct layout_node *nodes, int count, float w, float h) {
    layout_measure(nodes, count);
    layout_arrange(nodes, count, 0, 0, w, h);
}

static void test_fixed(void) {
    for (int dir = LAYOUT_COL; dir <= LAYOUT_ROW; dir++) {
        struct layout_node n[3];
        int count = 0;
        int box = add_box(n, &count, -1, (unsigned char)dir);
        for (int side = 0; side < 4; side++) {
            n[box].pad[side] = 10;
        }
        n[box].gap = 8;
        int a = add(n, &count, box, 100, 30);
        int b = add(n, &count, box, 80, 40);
        lay_out(n, count, 400, 200);

        CHECK(NEAR(n[a].x, 10) && NEAR(n[a].y, 10));
        CHECK(NEAR(n[a].width, 100) && NEAR(n[a].height, 30));
        if (dir == LAYOUT_ROW) {
            CHECK(NEAR(n[b].x, 118) && NEAR(n[b].y, 10));
        } else {
            CHECK(NEAR(n[b].x, 10) && NEAR(n[b].y, 48));
        }
    }
}

static void test_natural_size(void) {
    struct layout_node n[4];
    int count = 0;
    int root = add_box(n, &count, -1, LAYOUT_COL);
    int col = add_box(n, &count, root, LAYOUT_COL);
    for (int side = 0; side < 4; side++) {
        n[col].pad[side] = 8;
    }
    n[col].gap = 4;
    add(n, &count, col, 40, 16); /* "Hello" at 8 px a character */
    add(n, &count, col, 72, 16); /* "Native UI" */
    lay_out(n, count, 800, 600);
    CHECK(NEAR(n[col].width, 88) && NEAR(n[col].height, 52));
}

static void test_grow(void) {
    struct layout_node n[4];
    int count = 0;
    int row = add_box(n, &count, -1, LAYOUT_ROW);
    n[row].gap = 10;
    int a = add(n, &count, row, 100, 40);
    int b = add(n, &count, row, 0, 40);
    int c = add(n, &count, row, 0, 40);
    n[b].grow = 1;
    n[c].grow = 2;
    lay_out(n, count, 500, 80);
    CHECK(NEAR(n[a].width, 100));
    CHECK(fabsf(n[b].width - 126.67f) < 0.05f);
    CHECK(fabsf(n[c].width - 253.33f) < 0.05f);
}

static void test_justify(void) {
    static const struct {
        unsigned char justify;
        float a, b;
    } cases[] = {
        { LAYOUT_START, 0, 50 },
        { LAYOUT_CENTER, 100, 150 },
        { LAYOUT_END, 200, 250 },
        { LAYOUT_BETWEEN, 0, 250 },
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        struct layout_node n[3];
        int count = 0;
        int row = add_box(n, &count, -1, LAYOUT_ROW);
        n[row].justify = cases[i].justify;
        int a = add(n, &count, row, 50, 30);
        int b = add(n, &count, row, 50, 30);
        lay_out(n, count, 300, 100);
        CHECK(NEAR(n[a].x, cases[i].a) && NEAR(n[b].x, cases[i].b));
    }

    static const struct {
        unsigned char items;
        float y, h;
    } across[] = {
        { LAYOUT_START, 0, 30 },
        { LAYOUT_CENTER, 35, 30 },
        { LAYOUT_END, 70, 30 },
        { LAYOUT_STRETCH, 0, 100 },
    };
    for (size_t i = 0; i < sizeof across / sizeof across[0]; i++) {
        struct layout_node n[2];
        int count = 0;
        int row = add_box(n, &count, -1, LAYOUT_ROW);
        n[row].items = across[i].items;
        int a = add(n, &count, row, 50, 30);
        lay_out(n, count, 300, 100);
        CHECK(NEAR(n[a].y, across[i].y) && NEAR(n[a].height, across[i].h));
    }
}

/* The bar from the plan: equal flex-1 sides keep the clock centred in the
 * window, whatever is on either side. */
static void test_centred_clock(void) {
    struct layout_node n[6];
    int count = 0;
    int row = add_box(n, &count, -1, LAYOUT_ROW);
    n[row].gap = 8;
    int left = add_box(n, &count, row, LAYOUT_ROW);
    add(n, &count, left, 40, 20);
    int clock = add(n, &count, row, 60, 20);
    int right = add_box(n, &count, row, LAYOUT_ROW);
    add(n, &count, right, 100, 20);
    n[left].grow = n[right].grow = 1;
    n[left].basis_zero = n[right].basis_zero = true;
    lay_out(n, count, 800, 32);
    CHECK(NEAR(n[clock].x + n[clock].width / 2, 400));
    CHECK(NEAR(n[left].width, n[right].width));
}

/* flex_1 children are equal until one needs more for its contents. */
static void test_flex_minimum(void) {
    struct layout_node n[8];
    int count = 0;
    int col = add_box(n, &count, -1, LAYOUT_COL);
    n[col].gap = 10;
    n[col].items = LAYOUT_STRETCH;
    int tall = add_box(n, &count, col, LAYOUT_COL);
    add(n, &count, tall, 50, 150);
    int low = add_box(n, &count, col, LAYOUT_COL);
    add(n, &count, low, 50, 40);
    int bar = add(n, &count, col, 50, 30); /* draws at any height */
    n[bar].min_h = 0;
    n[tall].grow = n[low].grow = n[bar].grow = 1;
    n[tall].basis_zero = n[low].basis_zero = n[bar].basis_zero = true;

    lay_out(n, count, 100, 620); /* room for equal shares */
    CHECK(NEAR(n[tall].height, 200) && NEAR(n[low].height, 200));
    lay_out(n, count, 100, 270); /* the others share what's left */
    CHECK(NEAR(n[tall].height, 150) && NEAR(n[low].height, 50));
    CHECK(NEAR(n[low].y, 160) && NEAR(n[bar].height, 50));
    lay_out(n, count, 100, 230); /* a second one reaches its minimum */
    CHECK(NEAR(n[low].height, 40) && NEAR(n[bar].height, 20));
    lay_out(n, count, 100, 100); /* too short: spill, but never overlap */
    CHECK(NEAR(n[tall].height, 150) && NEAR(n[low].y, 160));
    CHECK(NEAR(n[low].height, 40) && NEAR(n[bar].height, 0));

    /* A child that scrolls gives way, even inside another box. */
    struct layout_scroll scroll = { 0 };
    n[tall].scroll = &scroll;
    lay_out(n, count, 100, 170);
    CHECK(NEAR(n[tall].height, 50) && NEAR(scroll.max, 100));
    n[tall].scroll = NULL;
    count = 0;
    col = add_box(n, &count, -1, LAYOUT_COL);
    int card = add_box(n, &count, col, LAYOUT_COL);
    int title = add(n, &count, card, 50, 20);
    int list = add_box(n, &count, card, LAYOUT_COL);
    add(n, &count, list, 50, 500);
    n[card].grow = n[list].grow = 1;
    n[card].basis_zero = n[list].basis_zero = true;
    n[list].scroll = &scroll;
    lay_out(n, count, 100, 100);
    CHECK(NEAR(n[card].height, 100) && NEAR(n[title].height, 20));
    CHECK(NEAR(n[list].height, 80) && NEAR(scroll.max, 420));

    /* In a scrolling parent, minimums are what overflows. */
    count = 0;
    scroll = (struct layout_scroll){ 0 };
    col = add_box(n, &count, -1, LAYOUT_COL);
    n[col].scroll = &scroll;
    for (int i = 0; i < 2; i++) {
        int box = add(n, &count, col, 50, 80);
        n[box].grow = 1;
        n[box].basis_zero = true;
    }
    lay_out(n, count, 100, 100);
    CHECK(NEAR(n[2].y, 80) && NEAR(scroll.max, 60));
}

/* Equal columns filled row by row, as CSS lays out grid-cols-2. */
static void test_width_limits(void) {
    struct layout_node n[6];
    int count = 0;
    int row = add_box(n, &count, -1, LAYOUT_ROW);
    n[row].gap = 10;
    int a = add_box(n, &count, row, LAYOUT_COL);
    int b = add_box(n, &count, row, LAYOUT_COL);
    int c = add_box(n, &count, row, LAYOUT_COL);
    int in = add(n, &count, b, 100, 20);
    n[a].grow = n[b].grow = n[c].grow = 1;
    n[a].basis_zero = n[b].basis_zero = n[c].basis_zero = true;

    /* What one can't use goes to the others. */
    n[a].cap_w = 40;
    lay_out(n, count, 320, 50);
    CHECK(NEAR(n[a].width, 40) && NEAR(n[b].width, 130));
    CHECK(NEAR(n[c].width, 130) && NEAR(n[c].x, 190));

    /* One needs more and one can use less. CSS settles the minimum first,
     * as it pushes the harder, and then nobody is over the maximum. */
    lay_out(n, count, 150, 50);
    CHECK(NEAR(n[b].width, 100) && NEAR(n[a].width, 15));
    CHECK(NEAR(n[c].width, 15));

    /* A minimum replaces what the contents need. */
    n[b].floor_w = 0;
    lay_out(n, count, 110, 50);
    CHECK(NEAR(n[a].width, 30) && NEAR(n[b].width, 30));
    CHECK(NEAR(n[in].width, 100));
    n[b].floor_w = 50;
    lay_out(n, count, 110, 50);
    CHECK(NEAR(n[a].width, 20) && NEAR(n[b].width, 50));

    /* With all of them at the maximum, justify has what is left. */
    n[b].floor_w = -1;
    n[a].cap_w = n[b].cap_w = n[c].cap_w = 40;
    n[a].grow = 0.1f;
    n[b].grow = 0.2f;
    n[c].grow = 0.3f;
    n[row].justify = LAYOUT_END;
    lay_out(n, count, 320, 50);
    CHECK(NEAR(n[a].x, 180) && NEAR(n[c].x + n[c].width, 320));

    /* The minimum wins. */
    n[a].floor_w = 60;
    lay_out(n, count, 320, 50);
    CHECK(NEAR(n[a].width, 60) && NEAR(n[b].width, 40));

    /* Short of room, one goes down to its minimum and the other further. */
    count = 0;
    row = add_box(n, &count, -1, LAYOUT_ROW);
    a = add(n, &count, row, 100, 20);
    b = add(n, &count, row, 100, 20);
    n[a].shrinks = n[b].shrinks = true;
    n[a].min_w = n[b].min_w = 10;
    n[a].floor_w = 80;
    lay_out(n, count, 120, 50);
    CHECK(NEAR(n[a].width, 80) && NEAR(n[b].width, 40));

    /* Stacked, in a grid and laid over, it stops at the maximum too. */
    count = 0;
    int col = add_box(n, &count, -1, LAYOUT_COL);
    n[col].items = LAYOUT_STRETCH;
    a = add(n, &count, col, 20, 20);
    b = add(n, &count, col, 20, 20);
    int over = add(n, &count, col, 20, 20);
    layout_detach(n, over);
    n[over].pin = 15;
    n[a].cap_w = n[over].cap_w = 50;
    n[b].w_mode = LAYOUT_FULL;
    n[b].floor_w = 300;
    lay_out(n, count, 200, 90);
    CHECK(NEAR(n[a].width, 50) && NEAR(n[a].x, 0));
    CHECK(NEAR(n[b].width, 300));
    CHECK(NEAR(n[over].width, 50) && NEAR(n[over].height, 90));
    n[col].columns = 2;
    lay_out(n, count, 200, 90);
    CHECK(NEAR(n[a].width, 50) && NEAR(n[b].x, 100));
}

static void test_grid(void) {
    struct layout_node n[6];
    int count = 0;
    int grid = add_box(n, &count, -1, LAYOUT_COL);
    n[grid].columns = 2;
    n[grid].gap = 10;
    n[grid].items = LAYOUT_STRETCH;
    for (int side = 0; side < 4; side++) {
        n[grid].pad[side] = 5;
    }
    int a = add(n, &count, grid, 40, 20);
    int b = add(n, &count, grid, 70, 30);
    int c = add(n, &count, grid, 10, 50);

    layout_measure(n, count);
    CHECK(NEAR(n[grid].natural_w, 160) && NEAR(n[grid].natural_h, 100));
    layout_arrange(n, count, 0, 0, 220, 100);
    CHECK(NEAR(n[a].x, 5) && NEAR(n[a].y, 5));
    CHECK(NEAR(n[a].width, 100) && NEAR(n[a].height, 30));
    CHECK(NEAR(n[b].x, 115) && NEAR(n[b].width, 100));
    CHECK(NEAR(n[c].x, 5) && NEAR(n[c].y, 45) && NEAR(n[c].height, 50));

    /* Spare height is shared by the rows, and items places children. */
    n[grid].items = LAYOUT_END;
    layout_arrange(n, count, 0, 0, 220, 140);
    CHECK(NEAR(n[a].y, 35) && NEAR(n[a].height, 20));
    CHECK(NEAR(n[b].y, 25) && NEAR(n[c].y, 85));

    /* Too short: a scrolling grid leaves room for the thumb. */
    struct layout_scroll scroll = { .offset = 500 };
    n[grid].scroll = &scroll;
    layout_arrange(n, count, 0, 0, 220, 60);
    CHECK(NEAR(scroll.max, 40) && NEAR(scroll.offset, 40));
    CHECK(NEAR(n[a].width, 94) && NEAR(n[b].x, 109));

    /* An empty grid is only its padding. */
    count = 1;
    n[grid].first_child = n[grid].last_child = LAYOUT_NONE;
    n[grid].scroll = NULL;
    lay_out(n, count, 220, 60);
    CHECK(NEAR(n[grid].natural_h, 10) && NEAR(n[grid].natural_w, 20));
}

/* A wide 0 and a tall =, as on a calculator:
 *
 *     1 2 =
 *     0 0 =
 *     3 3 3
 */
static void test_grid_spans(void) {
    struct layout_node n[8];
    int count = 0;
    int grid = add_box(n, &count, -1, LAYOUT_COL);
    n[grid].columns = 3;
    n[grid].gap = 10;
    n[grid].items = LAYOUT_STRETCH;
    int one = add(n, &count, grid, 20, 20);
    int two = add(n, &count, grid, 20, 20);
    int equals = add(n, &count, grid, 20, 80);
    int zero = add(n, &count, grid, 90, 20);
    int three = add(n, &count, grid, 20, 20);
    n[equals].row_span = 2;
    n[zero].col_span = 2;
    n[three].col_span = 9; /* as many as there are */
    layout_measure(n, count);
    /* Half of 90 less a gap is the widest column. The tall one makes the
     * two rows it is in 35 each. */
    CHECK(NEAR(n[grid].natural_w, 3 * 40 + 20));
    CHECK(NEAR(n[grid].natural_h, 35 + 10 + 35 + 10 + 20));

    /* The rows share the spare 30. */
    layout_arrange(n, count, 0, 0, 320, 140);
    CHECK(NEAR(n[one].width, 100) && NEAR(n[one].height, 45));
    CHECK(NEAR(n[two].x, 110) && NEAR(n[equals].x, 220));
    CHECK(NEAR(n[equals].y, 0) && NEAR(n[equals].height, 100));
    CHECK(NEAR(n[zero].x, 0) && NEAR(n[zero].y, 55));
    CHECK(NEAR(n[zero].width, 210) && NEAR(n[zero].height, 45));
    CHECK(NEAR(n[three].y, 110) && NEAR(n[three].width, 320));
    CHECK(NEAR(n[three].height, 30));

    /* What is too wide for the rest of a row starts the next. */
    count = 0;
    grid = add_box(n, &count, -1, LAYOUT_COL);
    n[grid].columns = 3;
    add(n, &count, grid, 10, 10);
    add(n, &count, grid, 10, 10);
    int wide = add(n, &count, grid, 10, 10);
    int next = add(n, &count, grid, 10, 10);
    n[wide].col_span = 2;
    lay_out(n, count, 90, 20);
    CHECK(NEAR(n[wide].x, 0) && NEAR(n[wide].y, 10));
    CHECK(NEAR(n[next].x, 60) && NEAR(n[next].y, 10));

    /* Tall ones at the left push the others along, and may end in a row
     * where nothing starts. */
    count = 0;
    grid = add_box(n, &count, -1, LAYOUT_COL);
    n[grid].columns = 2;
    int tall = add(n, &count, grid, 10, 90);
    int b = add(n, &count, grid, 10, 10);
    int c = add(n, &count, grid, 10, 10);
    n[tall].row_span = 3;
    lay_out(n, count, 100, 90);
    CHECK(NEAR(n[grid].natural_h, 90));
    CHECK(NEAR(n[b].x, 50) && NEAR(n[c].x, 50));
    CHECK(n[c].row == 1 && n[grid].rows == 3 && n[c].y > n[b].y);
}

static void test_height_limits(void) {
    struct layout_node n[5];
    int count = 0;
    int col = add_box(n, &count, -1, LAYOUT_COL);
    n[col].items = LAYOUT_STRETCH;
    int a = add_box(n, &count, col, LAYOUT_COL);
    int b = add_box(n, &count, col, LAYOUT_COL);
    n[a].grow = n[b].grow = 1;
    n[a].cap_h = 40;
    lay_out(n, count, 50, 200);
    CHECK(NEAR(n[a].height, 40) && NEAR(n[b].height, 160));
    n[b].grow = 0;
    n[b].floor_h = 70;
    lay_out(n, count, 50, 200);
    CHECK(NEAR(n[b].height, 70) && NEAR(n[col].natural_h, 70));

    /* Across a row, too. */
    n[col].dir = LAYOUT_ROW;
    lay_out(n, count, 200, 50);
    CHECK(NEAR(n[a].height, 40) && NEAR(n[b].height, 70));

    /* A list is as tall as its items, up to where it scrolls. */
    count = 0;
    col = add_box(n, &count, -1, LAYOUT_COL);
    int list = add_box(n, &count, col, LAYOUT_COL);
    int item = add(n, &count, list, 30, 30);
    struct layout_scroll scroll = { 0 };
    n[list].scroll = &scroll;
    n[list].cap_h = 50;
    lay_out(n, count, 100, 100);
    CHECK(NEAR(n[list].height, 30) && scroll.max == 0);
    n[item].natural_h = n[item].min_h = 90;
    lay_out(n, count, 100, 100);
    CHECK(NEAR(n[list].height, 50) && NEAR(scroll.max, 40));
    CHECK(NEAR(n[list].width, 30 + SCROLL_GUTTER));
}

static void test_lines(void) {
    struct layout_node n[6];
    int count = 0;
    int col = add_box(n, &count, -1, LAYOUT_COL);
    n[col].items = LAYOUT_STRETCH;
    int row = add_box(n, &count, col, LAYOUT_ROW);
    n[row].wrap = true;
    n[row].gap = 10;
    n[row].pad[LAYOUT_LEFT] = n[row].pad[LAYOUT_TOP] = 5;
    int a = add(n, &count, row, 50, 20);
    int b = add(n, &count, row, 50, 30);
    int c = add(n, &count, row, 60, 20);
    int after = add(n, &count, col, 10, 10);
    lay_out(n, count, 300, 200);
    CHECK(NEAR(n[row].natural_w, 5 + 50 + 10 + 50 + 10 + 60));
    CHECK(NEAR(n[row].min_w, 65) && NEAR(n[row].natural_h, 35));
    CHECK(NEAR(n[c].x, 125) && NEAR(n[c].y, 5));

    /* 115 is just enough for two. */
    for (int turn = 0; turn < 2; turn++) {
        lay_out(n, count, 115, 200);
        n[row].wrap_w = n[row].width;
    }
    CHECK(NEAR(n[b].x, 65) && NEAR(n[b].y, 5));
    CHECK(NEAR(n[c].x, 5) && NEAR(n[c].y, 45));
    CHECK(NEAR(n[row].height, 65) && NEAR(n[after].y, 65));

    /* Each line has its own room to share, and its own height. */
    n[a].grow = n[b].grow = n[c].grow = 1;
    n[row].items = LAYOUT_CENTER;
    lay_out(n, count, 135, 200);
    CHECK(NEAR(n[a].width, 60) && NEAR(n[a].y, 10));
    CHECK(NEAR(n[c].width, 130) && NEAR(n[c].y, 45));

    /* Too wide even alone, it sticks out. */
    lay_out(n, count, 45, 200);
    CHECK(NEAR(n[a].x, 5) && NEAR(n[b].x, 5) && NEAR(n[c].x, 5));
    CHECK(NEAR(n[a].width, 50) && n[c].y > n[b].y);
}

/* Tailwind's `grow overflow-y-auto` scrolls: only children that scroll give
 * up height, and only as much as is missing. */
static void test_scroll_shrinks(void) {
    struct layout_node n[4];
    int count = 0;
    struct layout_scroll scroll = { 0 };
    int col = add_box(n, &count, -1, LAYOUT_COL);
    int header = add(n, &count, col, 50, 30);
    int list = add_box(n, &count, col, LAYOUT_COL);
    add(n, &count, list, 50, 200);
    n[list].grow = 1;
    n[list].scroll = &scroll;
    lay_out(n, count, 100, 100);
    CHECK(NEAR(n[header].height, 30));
    CHECK(NEAR(n[list].height, 70) && NEAR(scroll.max, 130));

    layout_arrange(n, count, 0, 0, 100, 300);
    CHECK(NEAR(n[list].height, 270) && NEAR(scroll.max, 0));

    /* A height of its own is kept. */
    n[list].h_mode = LAYOUT_FIXED;
    n[list].h = 90;
    lay_out(n, count, 100, 100);
    CHECK(NEAR(n[list].height, 90) && NEAR(scroll.max, 110));
}

/* Whole frames. */

/* Render app at width x height logical pixels and scale120. */
static void render(const sw_app *app, int width, int height, unsigned scale120,
                   const char *name, const char *golden_dir,
                   const char *out_dir) {
    sw_ui ui;
    CHECK(ui_init(&ui, app));
    ui.width = width;
    ui.height = height;
    ui_set_scale(&ui, scale120);
    int bw = width * (int)scale120 / 120, bh = height * (int)scale120 / 120;
    uint32_t *pixels = malloc(sizeof *pixels * (size_t)bw * bh);
    ui_render_settled(&ui, pixels, bw, bh, NULL);
    /* A second frame reuses the arrays and must give the same picture. */
    uint32_t *again = malloc(sizeof *again * (size_t)bw * bh);
    ui_render(&ui, again, bw, bh);
    CHECK(memcmp(pixels, again, sizeof *pixels * (size_t)bw * bh) == 0);
    failures += golden(pixels, bw, bh, name, golden_dir, out_dir);
    free(again);
    free(pixels);
    ui_free(&ui);
}

/* The system monitor from the plan, with made-up numbers. */
struct monitor {
    float cpu, mem;
    const char *cpu_text, *mem_text;
    float history[60];
};

static void meter(sw_ui *ui, const char *name, float pct, const char *value) {
    sw_div(ui, sw_s.flex_1, sw_s.p(3), sw_s.bg.base_200, sw_s.rounded.lg) {
        sw_div(ui, sw_s.flex_row, sw_s.w_full, sw_s.justify.between) {
            sw_label(ui, name, sw_s.font.bold);
            sw_label(ui, value, sw_s.text.muted, sw_s.whitespace_nowrap);
        }
        sw_progress(ui, pct, sw_s.w_full,
                    pct > 85 ? sw_s.bg.error : sw_s.bg.primary);
    }
}

static void monitor_draw(sw_ui *ui, void *data) {
    struct monitor *m = data;

    sw_div(ui, sw_s.flex_row, sw_s.items.center, sw_s.w_full) {
        sw_label(ui, "System", sw_s.text.lg, sw_s.font.bold);
        sw_spacer(ui);
        sw_btn(ui, "Pause", sw_s.ghost, sw_s.sm);
    }

    sw_div(ui, sw_s.flex_row, sw_s.w_full) {
        meter(ui, "CPU", m->cpu, m->cpu_text);
        meter(ui, "Memory", m->mem, m->mem_text);
    }

    sw_div(ui, sw_s.w_full, sw_s.grow(1), sw_s.p(3), sw_s.bg.base_200,
           sw_s.rounded.lg) {
        sw_label(ui, "CPU, last minute", sw_s.text.muted, sw_s.text.xs);
        sw_graph(ui, m->history, 60, sw_s.w_full, sw_s.grow(1),
                 sw_s.bg.primary);
    }
}

/* Buttons, a bar with a centred clock, and a warning, for the themes. */
static void widgets_draw(sw_ui *ui, void *data) {
    (void)data;
    sw_div(ui, sw_s.flex_row, sw_s.items.center, sw_s.w_full, sw_s.px(2),
           sw_s.py(1), sw_s.bg.base_200, sw_s.rounded.lg) {
        sw_div(ui, sw_s.flex_row, sw_s.flex_1) {
            sw_label(ui, "1 2 3", sw_s.font.bold);
        }
        sw_div(ui, sw_s.flex_row, sw_s.px(3), sw_s.py(0.5), sw_s.bg.primary,
               sw_s.rounded.full) {
            sw_label(ui, "12:34", sw_s.font.bold);
        }
        sw_div(ui, sw_s.flex_row, sw_s.items.center, sw_s.flex_1,
               sw_s.justify.end) {
            sw_icon(ui, sw_icon_battery_full);
            sw_label(ui, "87%");
        }
    }

    sw_div(ui, sw_s.flex_row, sw_s.items.center) {
        sw_btn(ui, "Default");
        sw_btn(ui, "Primary", sw_s.primary);
        sw_btn(ui, "Outline", sw_s.secondary, sw_s.outline);
        sw_btn(ui, "Ghost", sw_s.ghost);
        sw_btn(ui, "Delete", sw_s.error, sw_s.sm);
    }

    sw_div(ui, sw_s.flex_row, sw_s.w_full, sw_s.p(2), sw_s.bg.warning,
           sw_s.rounded.md) {
        sw_label(ui, "Battery low", sw_s.font.bold);
        sw_label(ui, "Plug in soon.");
    }

    sw_div(ui, sw_s.flex_row, sw_s.items.center) {
        sw_icon(ui, sw_icon_battery_medium, sw_s.text.success);
        sw_icon(ui, sw_icon_battery_low, sw_s.text.warning);
        sw_icon(ui, sw_icon_battery_warning, sw_s.text.error);
        sw_label(ui, "muted", sw_s.text.muted);
        sw_label(ui, "accent", sw_s.text.accent);
    }
}

/* Scroll areas keep their offsets as others come, go and move. */
struct many_views {
    int keys[5], count;
};

static void many_views_draw(sw_ui *ui, void *data) {
    const struct many_views *m = data;

    for (int i = 0; i < m->count; i++) {
        sw_key(ui, m->keys[i]) {
            sw_div(ui, sw_s.h(5), sw_s.overflow_y_auto) {
                sw_space(ui, 10, 100);
            }
        }
    }
}

static void test_many_views(void) {
    static const struct many_views frames[] = {
        { { 1, 2, 3, 4 }, 4 }, /* the same again */
        { { 1, 3, 4 }, 3 },    /* one gone */
        { { 4, 1, 3 }, 3 },    /* moved */
        { { 4, 9, 1, 3 }, 4 }, /* one new, at the top */
    };
    struct many_views m = frames[0];
    sw_app app = { .name = "views", .draw = many_views_draw, .state = &m };
    sw_ui ui;
    static uint32_t pixels[200 * 200];

    CHECK(ui_init(&ui, &app));
    ui.width = ui.height = 200;
    ui_render(&ui, pixels, 200, 200);
    /* Children of the window: a view, its space, a view, its space... */
    for (int i = 0; i < m.count; i++)
        ui.layout[1 + 2 * i].scroll->offset = 10.0f * (float)m.keys[i];
    for (size_t f = 0; f < sizeof frames / sizeof *frames; f++) {
        m = frames[f];
        ui_render(&ui, pixels, 200, 200);
        for (int i = 0; i < m.count; i++) {
            float want = m.keys[i] == 9 ? 0 : 10.0f * (float)m.keys[i];
            CHECK(NEAR(ui.layout[1 + 2 * i].scroll->offset, want));
        }
    }
    ui_free(&ui);
}

/* A long name beside two buttons, plainly and as sw_s.truncate has it. */
struct row_state {
    const char *name;
    bool centred, whole;
};

static void truncate_draw(sw_ui *ui, void *data) {
    const struct row_state *s = data;
    /* text.left is the default, so it changes nothing. */
    sw_style cut = s->whole ? sw_s.text.left : sw_s.truncate;

    sw_div(ui, sw_s.flex_row) {
        sw_label(ui, s->name, cut);
        sw_btn(ui, "Add");
    }
    sw_div(ui, s->centred ? sw_s.items.center : sw_s.items.stretch) {
        sw_label(ui, s->name, cut, sw_s.font.bold);
    }
}

static void test_truncate(void) {
    struct row_state s = { .name = "H\u00e9llo, a long name" };
    sw_app app = { .name = "truncate", .draw = truncate_draw, .state = &s };
    enum { W = 160, H = 100 };
    static uint32_t pixels[W * 2 * H * 2], again[W * 2 * H * 2];
    sw_ui ui;

    CHECK(ui_init(&ui, &app));
    ui.width = W;
    ui.height = H;
    for (unsigned scale = 120; scale <= 240; scale += 30) {
        int w = W * (int)scale / 120, h = H * (int)scale / 120;
        s.centred = scale % 60 == 0;
        ui_set_scale(&ui, scale);
        ui_render(&ui, pixels, w, h);
        /* window, row, label, button, column, label */
        const struct layout_node *n = ui.layout;
        CHECK(NEAR(n[2].width, 144 - 8 - n[3].width));
        CHECK(NEAR(n[3].x + n[3].width, 152));
        CHECK(NEAR(n[5].width, 144) && n[5].natural_w > 144);
        /* Nothing is painted between the label and the button. */
        int from = (int)((n[2].x + n[2].width + 2) * scale / 120);
        int to = (int)(n[3].x * scale / 120);
        int y = (int)((n[2].y + 9) * scale / 120);
        for (int x = from; x < to; x++)
            CHECK(pixels[y * w + x] == pixels[0]);
        /* Painting puts the text back as it was. */
        ui_render(&ui, again, w, h);
        CHECK(!memcmp(pixels, again, sizeof *pixels * (size_t)(w * h)));
    }

    /* In a window that just fits, truncate changes nothing at any scale. */
    s.name = "Hello";
    for (unsigned scale = 120; scale <= 240; scale += 10) {
        ui_set_scale(&ui, scale);
        ui.width = ui.height = 0;
        sw__fit(&ui);
        CHECK(ui.width < W && ui.height < H);
        int w = ui.width * (int)scale / 120;
        int h = ui.height * (int)scale / 120;
        s.whole = false;
        ui_render(&ui, pixels, w, h);
        s.whole = true;
        ui_render(&ui, again, w, h);
        CHECK(!memcmp(pixels, again, sizeof *pixels * (size_t)(w * h)));
    }
    ui_free(&ui);
}

/* Labels that wrap. */
static void wrap_draw(sw_ui *ui, void *data) {
    const char *text = data;

    sw_label(ui, text);         /* 1 */
    sw_div(ui, sw_s.flex_row) { /* 2 */
        sw_label(ui, "A name that is cut", sw_s.truncate);
        sw_label(ui, "2 GB");
    }
    sw_div(ui, sw_s.flex_row) { /* 5 */
        sw_div(ui) {            /* 6 */
            sw_label(ui, text);
        }
        sw_btn(ui, "Retry");
    }
    sw_div(ui, sw_s.items.start) { /* 9 */
        sw_label(ui, text);
    }
    sw_div(ui, sw_s.grid_cols(2)) { /* 11 */
        sw_label(ui, text);
        sw_label(ui, "x");
    }
    sw_label(ui, "one\ntwo", sw_s.whitespace_nowrap); /* 14 */
    sw_div(ui, sw_s.flex_row, sw_s.gap(0)) {          /* 15 */
        sw_label(ui, text, sw_s.flex_1);
        sw_label(ui, "unbreakable", sw_s.flex_1);
    }
}

static void test_wrap(void) {
    sw_app app = {
        .draw = wrap_draw,
        .state = "Swan could not reach the server. Try again.",
    };
    sw_ui ui;
    enum { W = 200, H = 900 };
    static uint32_t pixels[W * 2 * H * 2], again[W * 2 * H * 2];

    CHECK(ui_init(&ui, &app));
    for (unsigned scale = 120; scale <= 240; scale += 30) {
        ui_set_scale(&ui, scale);
        ui.width = W;
        ui.height = H;
        int w = W * (int)scale / 120, h = H * (int)scale / 120;
        /* Settled, as the button learns its height. */
        ui_render_settled(&ui, pixels, w, h, NULL);
        const struct layout_node *n = ui.layout;
        float line = n[14].height; /* always one */
        CHECK(n[1].height > 1.9f * line);
        CHECK(NEAR(n[2].y, n[1].y + n[1].height + 8));
        /* The size keeps its line, and the name gives way. */
        CHECK(NEAR(n[4].height, line));
        CHECK(NEAR(n[4].x + n[4].width, W - 8));
        /* A div around a label gives way for it. */
        CHECK(NEAR(n[8].x + n[8].width, W - 8));
        CHECK(n[6].height > 1.9f * line);
        CHECK(NEAR(n[5].height, n[6].height));
        CHECK(NEAR(n[10].width, W - 16));
        CHECK(NEAR(n[12].width, 88) && n[12].height > 3 * line);
        CHECK(NEAR(n[13].height, n[12].height));
        CHECK(n[17].width >= n[17].natural_w - 0.01f);
        CHECK(NEAR(n[16].width + n[17].width, W - 16));
        /* Painting puts the text back as it was. */
        ui_render(&ui, again, w, h);
        CHECK(!memcmp(pixels, again, sizeof *pixels * (size_t)(w * h)));
    }

    /* A window with only its width set is as tall as the wrapped text, and
     * one with neither fits the text on one line. */
    ui_set_scale(&ui, 120);
    ui.width = W;
    ui.height = 0;
    sw__fit(&ui);
    int fitted = ui.height;
    ui_render(&ui, pixels, W, fitted);
    int last = ui.layout[0].last_child;
    CHECK(NEAR(ceilf(ui.layout[last].y + ui.layout[last].height + 8),
               (float)fitted));
    ui.width = ui.height = 0;
    sw__fit(&ui);
    CHECK(ui.width > 2 * W && ui.height < fitted);
    /* Text is wider at some scales. A window that fits follows, so its
     * labels stay on one line; one that was resized is left alone. */
    int narrow = ui.width;
    for (unsigned scale = 240; scale >= 120; scale -= 30) {
        ui_set_scale(&ui, scale);
        CHECK(sw__fit_again(&ui));
        CHECK(scale != 240 || ui.width > narrow);
        ui_render(&ui, pixels, ui.width * (int)scale / 120,
                  ui.height * (int)scale / 120);
        CHECK(NEAR(ui.layout[1].height, ui.layout[14].height));
    }
    /* A compositor's least height doesn't stop the width. */
    ui.height += 20;
    ui_set_scale(&ui, 240);
    CHECK(sw__fit_again(&ui) && ui.width > narrow);
    ui.width += 10;
    CHECK(!sw__fit_again(&ui));
    ui_free(&ui);
}

/* The bar that appears once the text wraps takes some of its width. */
static void wrap_scroll_draw(sw_ui *ui, void *data) {
    (void)data;
    sw_div(ui, sw_s.overflow_y_auto, sw_s.h(20)) {
        for (int i = 0; i < 4; i++)
            sw_label(ui, "Some words that need two lines");
    }
}

static void test_wrap_scroll(void) {
    sw_app app = { .draw = wrap_scroll_draw };
    sw_ui ui;
    static uint32_t pixels[180 * 100];

    CHECK(ui_init(&ui, &app));
    ui.width = 180;
    ui.height = 100;
    ui_render(&ui, pixels, 180, 100);
    const struct layout_node *n = ui.layout;
    CHECK(NEAR(n[2].width, 180 - 16 - SCROLL_GUTTER));
    CHECK(NEAR(n[1].scroll->max, n[5].y + n[5].height - n[1].y - n[1].height));
    /* It stays at the end, which is further than without the wrapping. */
    float end = n[1].scroll->max;
    ui.pointer_inside = true;
    ui.pointer_x = ui.pointer_y = 20;
    CHECK(sw__scroll(&ui, 1000));
    for (int i = 0; i < 3; i++) {
        ui_render(&ui, pixels, 180, 100);
        CHECK(NEAR(ui.layout[1].scroll->offset, end));
    }
    ui_free(&ui);
}

/* Styles in bundles, grids and directions, checked through whole frames. */
static void styles_draw(sw_ui *ui, void *data) {
    (void)data;
    const sw_style box = SW_STYLE(sw_s.p(1), sw_s.h(10), sw_s.bg.base_200);
    const sw_style big = SW_STYLE(box, sw_s.h(20));

    sw_div(ui, sw_s.grid_cols(2), sw_s.gap(1)) {
        sw_div(ui, box, sw_s.p(2)) {
            sw_space(ui, 5, 5);
        }
        sw_div(ui, big) {
        }
    }
    sw_div(ui, sw_s.grid_cols(3), sw_s.flex_row) {
        sw_space(ui, 10, 10);
        sw_space(ui, 10, 10);
    }
}

static void test_bundles(void) {
    sw_app app = { .name = "styles", .draw = styles_draw };
    sw_ui ui;
    static uint32_t pixels[220 * 200];

    CHECK(ui_init(&ui, &app));
    ui.width = 220;
    ui.height = 200;
    ui_render(&ui, pixels, 220, 200);
    const struct layout_node *n = ui.layout;
    /* window, grid, box, its space, big, row, two spaces */
    CHECK(ui.count == 8);
    CHECK(NEAR(n[2].width, 100) && NEAR(n[2].height, 40));
    CHECK(NEAR(n[3].x - n[2].x, 8)); /* a later style beats the bundle */
    CHECK(NEAR(n[4].x, 112) && NEAR(n[4].height, 80));
    CHECK(NEAR(n[7].x - n[6].x, 18)); /* flex_row replaced the grid */
    ui_free(&ui);
}

static void intent_draw(sw_ui *ui, void *data) {
    (void)data;
    sw_label(ui, "not a button", sw_s.primary);
}

static void sideways_draw(sw_ui *ui, void *data) {
    (void)data;
    sw_div(ui, sw_s.flex_row, sw_s.overflow_y_auto) {
    }
}

static void truncate_btn_draw(sw_ui *ui, void *data) {
    (void)data;
    sw_btn(ui, "not a label", sw_s.truncate);
}

/* Misuse stops the app. Run it in a child, quietly. */
static void path_misuse_draw(sw_ui *ui, void *data) {
    (void)data;
    sw_space(ui, 20, 20);
    sw_path(ui, (sw_rect){ 0, 0, 20, 20 }, "M5 12 oops", 24, 2, sw_c.primary);
}

static void icon_label_draw(sw_ui *ui, void *data) {
    (void)data;
    sw_label(ui, "one", sw_s.icon(sw_icon_x));
}

static void stepper_draw(sw_ui *ui, void *data) {
    (void)data;
    int value = 1;
    sw_stepper(ui, &value, 8, 1, 1);
}

static void div_color_draw(sw_ui *ui, void *data) {
    (void)data;
    sw_div(ui, sw_s.primary)
        sw_label(ui, "one");
}

static void inset_misuse_draw(sw_ui *ui, void *data) {
    (void)data;
    sw_label(ui, "x", sw_s.top(2));
}

static void opacity_misuse_draw(sw_ui *ui, void *data) {
    (void)data;
    sw_label(ui, "x", sw_s.bg.primary, sw_s.bg_opacity(101));
}

static void hover_btn_draw(sw_ui *ui, void *data) {
    (void)data;
    sw_btn(ui, "x", sw_s.hover.bg.primary);
}

static void round_btn_draw(sw_ui *ui, void *data) {
    (void)data;
    sw_btn(ui, "x", sw_s.rounded_l.lg);
}

static void span_misuse_draw(sw_ui *ui, void *data) {
    (void)data;
    sw_label(ui, "x", sw_s.col_span(0));
}

static void max_w_misuse_draw(sw_ui *ui, void *data) {
    (void)data;
    sw_label(ui, "x", sw_s.max_w(-1));
}

#define FIELD_MISUSE(name, ...)                                                \
    static void name(sw_ui *ui, void *data) {                                  \
        char text[8] = "";                                                     \
        (void)data;                                                            \
        sw_input(ui, text, sizeof text, __VA_ARGS__);                          \
    }
FIELD_MISUSE(field_debounce_draw, sw_s.debounce(-1))
FIELD_MISUSE(field_gap_draw, sw_s.gap(1))
FIELD_MISUSE(field_center_draw, sw_s.items.center)
FIELD_MISUSE(field_disabled_draw, sw_s.disabled(true))
FIELD_MISUSE(field_outline_draw, sw_s.outline)
FIELD_MISUSE(field_dotted_draw, sw_s.dotted)

static void textarea_right_draw(sw_ui *ui, void *data) {
    char text[8] = "";
    (void)data;
    sw_textarea(ui, text, sizeof text, sw_s.text.right);
}

static void btn_padding_draw(sw_ui *ui, void *data) {
    (void)data;
    sw_btn(ui, "x", sw_s.px(1));
}

static void no_field_draw(sw_ui *ui, void *data) {
    (void)data;
    sw_input_insert(ui, "x");
}

static void test_misuse(void) {
    void (*const draws[])(sw_ui *, void *) = {
        intent_draw,         sideways_draw,     truncate_btn_draw,
        stepper_draw,        div_color_draw,    path_misuse_draw,
        icon_label_draw,     inset_misuse_draw, opacity_misuse_draw,
        hover_btn_draw,      round_btn_draw,    max_w_misuse_draw,
        field_gap_draw,      field_center_draw, field_disabled_draw,
        field_outline_draw,  field_dotted_draw, textarea_right_draw,
        btn_padding_draw,    no_field_draw,     span_misuse_draw,
        field_debounce_draw,
    };

    for (size_t i = 0; i < sizeof draws / sizeof *draws; i++) {
        pid_t child = fork();
        CHECK(child >= 0);
        if (child == 0) {
            sw_app app = { .name = "misuse", .draw = draws[i] };
            sw_ui ui;
            uint32_t pixel;
            fclose(stderr);
            if (ui_init(&ui, &app))
                ui_render(&ui, &pixel, 1, 1);
            _exit(0);
        }
        int status = 0;
        CHECK(waitpid(child, &status, 0) == child);
        CHECK(WIFSIGNALED(status) && WTERMSIG(status) == SIGABRT);
    }
}

struct window_seen {
    sw_pointer first;
    uint32_t content;
    int clicks;
};

static void window_style_draw(sw_ui *ui, void *data) {
    struct window_seen *s = data;
    s->content = sw_look_of(ui, SW_STYLE()).content;
    sw_space(ui, 30, 20, sw_s.pointer(&s->first));
    sw_space(ui, 30, 20);
    s->clicks += s->first.clicked;
}

/* sw_app.style: over the defaults, and only what a window can have. */
static void test_window_style(void) {
    static uint32_t pixels[100 * 100], again[100 * 100];
    struct window_seen s = { 0 };
    sw_app app = { .draw = window_style_draw, .state = &s };
    sw_ui ui;

    CHECK(ui_init(&ui, &app));
    sw__fit(&ui);
    CHECK(ui.width == 30 + 16 && ui.height == 20 + 8 + 20 + 16);
    CHECK(NEAR(ui.layout[1].x, 8) && NEAR(ui.layout[1].y, 8));
    ui_free(&ui);

    app.style = sw_s.p(0);
    CHECK(ui_init(&ui, &app));
    sw__fit(&ui);
    CHECK(ui.width == 30 && ui.height == 20 + 8 + 20);
    ui_render(&ui, pixels, ui.width, ui.height);
    CHECK(NEAR(ui.layout[1].x, 0) && NEAR(ui.layout[1].y, 0));
    /* A click at the very edge reaches what is there. */
    ui.pointer_inside = true;
    ui_move(&ui, 0, 0);
    ui_press(&ui, ui_widget_at(&ui, 0, 0));
    ui_release(&ui, ui_widget_at(&ui, 0, 0), 1000);
    ui_render(&ui, pixels, ui.width, ui.height);
    CHECK(s.clicks == 1);
    ui_free(&ui);

    app.style = SW_STYLE(sw_s.p(0), sw_s.gap(0), sw_s.flex_row,
                         sw_s.justify.end, sw_s.items.end, sw_s.bg.primary);
    CHECK(ui_init(&ui, &app));
    ui.width = ui.height = 100;
    ui_render(&ui, pixels, 100, 100);
    CHECK(NEAR(ui.layout[1].x, 40) && NEAR(ui.layout[1].y, 80));
    CHECK(NEAR(ui.layout[2].x, 70));
    CHECK(pixels[0] == ui.theme->colors[SW_PRIMARY]);
    CHECK(s.content == ui.theme->colors[SW_PRIMARY_CONTENT]);
    ui_free(&ui);

    const sw_style wrong[] = { sw_s.w(4),       sw_s.h(4),
                               sw_s.absolute,   sw_s.max_w(4),
                               sw_s.rounded.lg, sw_s.hover.bg.primary,
                               sw_s.grow(1) };
    for (size_t i = 0; i < sizeof wrong / sizeof *wrong; i++) {
        pid_t child = fork();
        CHECK(child >= 0);
        if (child == 0) {
            fclose(stderr);
            app.style = SW_STYLE(sw_s.p(0), wrong[i]);
            if (ui_init(&ui, &app))
                ui_render(&ui, again, 1, 1);
            _exit(0);
        }
        int status = 0;
        CHECK(waitpid(child, &status, 0) == child);
        CHECK(WIFSIGNALED(status) && WTERMSIG(status) == SIGABRT);
    }
}

/* The window's size, as draw sees it. */
struct size_seen {
    bool tiny, xs, sm, md, lg;
};

static void size_draw(sw_ui *ui, void *data) {
    *(struct size_seen *)data =
        (struct size_seen){ sw_tiny(ui), sw_xs(ui), sw_sm(ui), sw_md(ui),
                            sw_lg(ui) };
    sw_label(ui, "size");
}

static void test_window_sizes(void) {
    static const struct {
        int w, h;
        struct size_seen want;
    } cases[] = {
        { 255, 400, { .tiny = true } },
        { 256, 180, { 0 } },
        { 800, 179, { true, true, true, true, false } },
        { 480, 400, { .xs = true } },
        { 640, 400, { .xs = true, .sm = true } },
        { 768, 400, { .xs = true, .sm = true, .md = true } },
        { 1024, 400, { false, true, true, true, true } },
    };
    static uint32_t pixels[1024 * 400];
    struct size_seen seen;
    sw_app app = { .name = "size", .draw = size_draw, .state = &seen };

    for (size_t i = 0; i < sizeof cases / sizeof *cases; i++) {
        sw_ui ui;
        CHECK(ui_init(&ui, &app));
        ui.width = cases[i].w;
        ui.height = cases[i].h;
        ui_render(&ui, pixels, ui.width, ui.height);
        CHECK(!memcmp(&seen, &cases[i].want, sizeof seen));
        ui_free(&ui);
    }

    /* A window that fits its content isn't tiny, until it is resized. */
    sw_ui ui;
    CHECK(ui_init(&ui, &app));
    sw__fit(&ui);
    CHECK(!seen.tiny && ui.width < 256 && ui.height < 180);
    ui_render(&ui, pixels, ui.width, ui.height);
    CHECK(!seen.tiny);
    ui.width -= 1;
    ui_render(&ui, pixels, ui.width, ui.height);
    CHECK(seen.tiny);
    ui_free(&ui);
}

struct seen {
    bool hide, hide_field, cached;
    int clicks;
    char text[4];
    sw_selection field;
};

static void invisible_draw(sw_ui *ui, void *data) {
    struct seen *s = data;
    sw_div(ui, sw_s.bg.primary, sw_s.invisible(s->hide)) {
        sw_label(ui, "HHH", sw_s.invisible(false));
        s->clicks += sw_btn(ui, "HHH", sw_s.w_full);
        sw_space(ui, 20, 10);
        sw_fill(ui, (sw_rect){ 0, 0, 20, 10 }, 0, sw_c.error);
        sw_space_end(ui);
    }
    sw_input(ui, s->text, sizeof s->text, sw_s.ghost,
             sw_s.invisible(s->hide_field));
    s->field = sw_input_selection(ui);
    sw_div(ui, s->cached ? sw_s.cache(1) : SW_STYLE()) {
        sw_label(ui, "last");
    }
}

static void test_invisible(void) {
    enum { W = 120, H = 160 };
    static uint32_t pixels[W * H];
    struct seen s = { 0 };
    sw_app app = { .draw = invisible_draw, .state = &s };
    sw_ui ui;
    struct frame_cache cache = { 0 };

    CHECK(ui_init(&ui, &app));
    ui.width = W;
    ui.height = H;
    for (int cached = 0; cached < 2; cached++) {
        s.cached = cached;
        s.hide = s.hide_field = false;
        ui_render_settled(&ui, pixels, W, H, &cache);
        uint32_t back = ui.theme->colors[SW_BASE_100];
        const struct layout_node *box = &ui.layout[1];
        float below = ui.layout[ui.count - 1].y;
        int x = 60, y = (int)(ui.layout[3].y + 16), at = y * W + 10;
        uint64_t btn = ui_widget_at(&ui, x, y);
        CHECK(btn && pixels[at] != back);

        /* Nothing of it is left but its place. */
        s.hide = true;
        ui_render_settled(&ui, pixels, W, H, &cache);
        int shown = 0;
        for (int row = 0; row < (int)(box->y + box->height); row++)
            for (int col = 0; col < W; col++)
                shown += pixels[row * W + col] != back;
        CHECK(!shown && NEAR(ui.layout[ui.count - 1].y, below));
        CHECK(!ui_widget_at(&ui, x, y));
        CHECK(ui.last_hit_count == 1); /* the field */

        /* A field that goes out of sight lets go of the focus. */
        ui_tab(&ui, false);
        ui_render_settled(&ui, pixels, W, H, &cache);
        CHECK(s.field.focused);
        s.hide_field = true;
        ui_render_settled(&ui, pixels, W, H, &cache);
        CHECK(!s.field.focused && !ui.focus && !ui.last_hit_count);
    }
    free(cache.nodes);
    ui_free(&ui);
}

static void title_draw(sw_ui *ui, void *data) {
    int *clicks = data;
    sw_div(ui, sw_s.cache(1), sw_s.h(10)) {
        sw_label(ui, "top", sw_s.title("Over the top\nand below it"));
    }
    sw_div(ui, sw_s.flex_row, sw_s.title("Both")) {
        *clicks += sw_btn(ui, "a", sw_s.disabled(true), sw_s.title("Off"));
        *clicks += sw_btn(ui, "b", sw_s.primary);
    }
}

/* What a title covers: { 0 } if there is none. */
static struct rect title_box(sw_ui *ui, struct frame_cache *cache, float x,
                             float y) {
    enum { W = 160, H = 110 };
    static uint32_t pixels[W * H], plain[W * H];
    int left = W, top = H, right = -1, bottom = -1;

    ui_leave(ui);
    ui_render_settled(ui, plain, W, H, NULL);
    memcpy(pixels, plain, sizeof pixels);
    ui_render_settled(ui, pixels, W, H, cache);
    CHECK(!memcmp(pixels, plain, sizeof pixels));
    ui->pointer_inside = true;
    ui_move(ui, x, y);
    ui_render_settled(ui, pixels, W, H, cache);
    uint32_t color = ui->theme->colors[SW_ERROR];
    for (int i = 0; i < W * H; i++) {
        if (pixels[i] != color)
            continue;
        left = i % W < left ? i % W : left;
        right = i % W > right ? i % W : right;
        top = i / W < top ? i / W : top;
        bottom = i / W;
    }
    return right < 0 ? (struct rect){ 0 }
                     : (struct rect){ left - 1, top - 1, right + 3 - left,
                                      bottom + 3 - top }; /* its edge */
}

static void test_title(void) {
    sw_theme theme = *sw_theme_find("dark");
    int clicks = 0;
    sw_app app = {
        .draw = title_draw,
        .state = &clicks,
        .custom_theme = &theme,
    };
    struct frame_cache cache = { 0 };
    sw_ui ui;

    /* A colour that only a title has. */
    theme.colors[SW_NEUTRAL] = theme.colors[SW_ERROR];
    theme.colors[SW_NEUTRAL_CONTENT] = theme.colors[SW_BASE_100];
    CHECK(ui_init(&ui, &app));
    ui.width = 160;
    ui.height = 110;
    CHECK(!title_box(&ui, &cache, 80, 105).w);

    /* No room above, so below. Two lines of 16, in a window's width. */
    struct rect r = title_box(&ui, &cache, 20, 15);
    const struct layout_node *top = &ui.layout[2];
    CHECK(r.y == (int)(top->y + top->height) + 4 && r.h > 32 && r.h < 48);
    CHECK(r.x >= 4 && r.x + r.w <= 156);

    /* Above a button that is off, the narrow title of its own. The other
     * has that of the div around it. */
    const struct layout_node *a = &ui.layout[4], *b = &ui.layout[5];
    struct rect off = title_box(&ui, &cache, a->x + 20, a->y + 10);
    CHECK(off.y + off.h == (int)a->y - 4 && off.x >= 4);
    CHECK(abs(off.x + off.w / 2 - (int)(a->x + a->width / 2)) <= 1);
    r = title_box(&ui, &cache, b->x + 20, b->y + 10);
    CHECK(r.w > off.w && r.y == off.y);
    CHECK(!ui_widget_at(&ui, (int)a->x + 20, (int)a->y + 10));

    /* It is gone while a button is down, and takes no clicks. */
    uint64_t id = ui_widget_at(&ui, (int)b->x + 20, (int)b->y + 10);
    ui_press(&ui, id);
    static uint32_t pixels[160 * 110];
    ui_render_settled(&ui, pixels, 160, 110, NULL);
    CHECK(!ui.titled);
    ui_release(&ui, id, 1000);
    ui_render_settled(&ui, pixels, 160, 110, NULL);
    CHECK(ui.titled && clicks == 1);
    free(cache.nodes);
    ui_free(&ui);
}

struct fit {
    const char *text;
    float width; /* of a bold 24 px label, with 4 px on each side */
    bool right;
};

static void fit_draw(sw_ui *ui, void *data) {
    const struct fit *f = data;
    sw_div(ui, sw_s.w_px(f->width), sw_s.items.start) {
        sw_label(ui, f->text, sw_s.text._2xl, sw_s.text.fit, sw_s.font.bold,
                 sw_s.px(1), f->right ? sw_s.text.right : sw_s.text.left);
        sw_label(ui, "below");
    }
}

/* Ten letters are 6 times as wide as the text is tall, nearly. */
static void test_fit(void) {
    enum { W = 300, H = 100 };
    static uint32_t pixels[2 * W * 2 * H];
    static const struct {
        float width, px;
    } cases[] = { { 280, 24 }, { 154, 24 }, { 120, 18 }, { 81, 12 } };
    struct fit f = { .text = "HHHHHHHHHH", .right = true };
    sw_app app = { .draw = fit_draw, .state = &f };
    sw_ui ui;

    for (int scale = 1; scale <= 2; scale++) {
        CHECK(ui_init(&ui, &app));
        ui.width = W;
        ui.height = H;
        ui_set_scale(&ui, (unsigned)scale * 120);
        int w = W * scale, h = H * scale, feet = 0;
        for (size_t i = 0; i < sizeof cases / sizeof *cases; i++) {
            f.width = cases[i].width;
            ui_render_settled(&ui, pixels, w, h, NULL);
            const struct layout_node *l = &ui.layout[2];
            uint32_t back = ui.theme->colors[SW_BASE_100];
            int low = 0, from = w, to = 0;
            for (int y = 0; y < (int)(l->y + l->height) * scale; y++)
                for (int x = 0; x < w; x++)
                    if (pixels[y * w + x] != back) {
                        low = y;
                        from = x < from ? x : from;
                        to = x > to ? x : to;
                    }
            float px = (float)(to - from) / (float)scale / 5.85f;
            CHECK(fabsf(px - cases[i].px) < 1.2f);
            CHECK(to <= (int)(l->x + l->width - 4) * scale);
            CHECK(to >= (int)(l->x + l->width - 8) * scale);
            /* Its feet stay, and so does what is below it. */
            feet = i ? feet : low;
            CHECK(abs(low - feet) <= 1);
            CHECK(NEAR(l->height, ui.layout[3].y - 16) && l->height > 30);
        }
        /* It can get as narrow as it is in 12 px, and no further. */
        CHECK(ui.layout[2].min_w > 78 && ui.layout[2].min_w < 86);
        ui_free(&ui);
    }
}

/* Everything that can have text, in sizes of its own. It all has an H, whose
 * feet are where the text stands. */
static void wrap_limits_draw(sw_ui *ui, void *data) {
    int size = *(int *)data;
    for (int i = 0; i < 3; i++) {
        sw_div(ui, sw_s.flex_row, sw_s.flex_wrap,
               sw_s.w_px(size == 30 ? 99 : 100)) {
            sw_space(ui, 1, 10, sw_s.w_full,
                     i == 0 ? sw_s.max_w_px(60) : SW_STYLE(),
                     i == 2 ? sw_s.flex_1 : SW_STYLE());
            sw_space(ui, 32, 10);
        }
    }
    sw_div(ui, sw_s.flex_row, sw_s.items.baseline) {
        sw_label(ui, "H");
        sw_div(ui, sw_s.flex_row, sw_s.items.baseline, sw_s.flex_wrap,
               sw_s.p(1), sw_s.w_px(size == 50 ? 200 : 40)) {
            sw_label(ui, "H");
            sw_label(ui, "HH", sw_s.text.px(size));
        }
    }
}

static void test_wrap_limits(void) {
    uint32_t pixels[300 * 300];
    for (int size = 30; size <= 50; size += 10) {
        sw_app app = { .draw = wrap_limits_draw,
                       .state = &size,
                       .width = 300,
                       .height = 300 };
        sw_ui ui;
        CHECK(ui_init(&ui, &app));
        ui_render_settled(&ui, pixels, 300, 300, NULL);
        struct layout_node *l = ui.layout;
        CHECK(l[2].width == 60);
        CHECK((l[2].y == l[3].y) == (size != 30));
        CHECK(l[5].y < l[6].y);
        CHECK(l[8].y == l[9].y);
        CHECK(NEAR(l[11].y, l[13].y));
        CHECK((l[14].y > l[13].y) == (size != 50));
        ui_free(&ui);
    }
}

static void baseline_draw(sw_ui *ui, void *data) {
    static char text[] = "H", note[] = "H";
    bool wrap = *(bool *)data;
    sw_div(ui, sw_s.flex_row, sw_s.items.baseline,
           wrap ? sw_s.flex_wrap : SW_STYLE()) {
        sw_label(ui, "H", sw_s.text.xs);
        sw_label(ui, "H", sw_s.text._2xl, sw_s.py(2));
        sw_btn(ui, "H", sw_s.lg, sw_s.ghost);
        sw_input(ui, text, sizeof text, sw_s.w(12), sw_s.ghost);
        sw_div(ui, sw_s.p(1)) {
            sw_label(ui, "H", sw_s.text.lg);
            sw_label(ui, "--");
        }
        sw_div(ui, sw_s.flex_row, sw_s.items.center) {
            sw_label(ui, "H");
            sw_space(ui, 4, 60);
        }
        sw_textarea(ui, note, sizeof note, sw_s.w(12), sw_s.h(6), sw_s.ghost);
        sw_space(ui, 10, 5, sw_s.bg.base_content);
    }
}

/* The row of the lowest pixel of text or box in each part. */
static void test_baseline(void) {
    enum { W = 500, H = 140 };
    static uint32_t pixels[W * H];
    bool wrap = false;
    sw_app app = { .draw = baseline_draw, .state = &wrap };
    sw_ui ui;

    for (int turn = 0; turn < 2; turn++, wrap = true) {
        CHECK(ui_init(&ui, &app));
        ui.width = W;
        ui.height = H;
        ui_render_settled(&ui, pixels, W, H, NULL);
        uint32_t back = ui.theme->colors[SW_BASE_100];
        int feet[8], count = 0;
        for (int id = 2; id < ui.count; id++) {
            const struct layout_node *l = &ui.layout[id];
            if (l->parent != 1)
                continue;
            feet[count] = 0;
            /* Not the second line in the div of two. */
            int until = count == 4 ? (int)(l->y + 28) : H;
            for (int y = (int)l->y; y < until; y++)
                for (int x = (int)l->x; x < l->x + l->width; x++)
                    if (pixels[y * W + x] != back)
                        feet[count] = y;
            count++;
        }
        CHECK(count == 8);
        for (int i = 1; i < count; i++)
            CHECK(abs(feet[i] - feet[0]) <= 1);
        /* Nothing sticks out of the row at the top or the bottom. */
        const struct layout_node *row = &ui.layout[1];
        for (int id = 2; id < ui.count; id++) {
            const struct layout_node *l = &ui.layout[id];
            CHECK(l->y >= row->y - 0.01f &&
                  l->y + l->height <= row->y + row->height + 0.01f);
        }
        ui_free(&ui);
    }
}

/* A row that wraps, under a div that asks how much room it has. */
struct room_seen {
    sw_rect room, window;
    int draws;
};

static void room_draw(sw_ui *ui, void *data) {
    struct room_seen *s = data;
    s->draws++;
    s->window = sw_div_rect(ui);
    sw_div(ui, sw_s.flex_row, sw_s.gap(0)) {
        sw_space(ui, 100, 10);
        sw_div(ui, sw_s.flex_1, sw_s.min_w(0), sw_s.p(1)) {
            sw_key(ui, 1) {
                s->room = sw_div_rect(ui);
            }
            if (sw_div_rect(ui).w >= 60)
                sw_space(ui, 60, 40);
        }
    }
    sw_div(ui, sw_s.flex_row, sw_s.flex_wrap) {
        for (int i = 0; i < 4; i++)
            sw_label(ui, "one two", sw_s.min_h(5));
    }
    sw_label(ui, "last");
}

static void test_room(void) {
    static uint32_t pixels[300 * 200];
    struct room_seen s = { 0 };
    sw_app app = { .draw = room_draw, .state = &s };
    sw_ui ui;

    CHECK(ui_init(&ui, &app));
    sw__fit(&ui); /* on one line */
    CHECK(s.room.w == 0 && ui.width == 16 + 4 * 56 + 3 * 8);
    ui.width = 216;
    ui.height = 200;
    ui_render_settled(&ui, pixels, 216, 200, NULL);
    CHECK(!ui.acted && s.window.w == 200 && s.window.h == 184);
    CHECK(s.room.w == 92 && s.room.h == 40);
    /* The labels are on two lines of 20, and the last is below both. */
    const struct layout_node *last = &ui.layout[ui.count - 1];
    const struct layout_node *fourth = last - 1;
    CHECK(NEAR(fourth->x, 8) && NEAR(fourth->height, 20));
    CHECK(NEAR(last->y, fourth->y + 20 + 8));

    /* It hears of another size in the frame that has it, and only then. */
    s.draws = 0;
    ui_render_settled(&ui, pixels, 216, 200, NULL);
    CHECK(s.draws == 1);
    ui.width = 160;
    ui_render_settled(&ui, pixels, 160, 200, NULL);
    CHECK(s.draws == 4 && s.room.w == 36 && s.room.h == 2);
    ui_free(&ui);
}

/* sw_set_theme switches from the next frame, and refuses unknown names. */
static void theme_switch_draw(sw_ui *ui, void *data) {
    const char **want = data;
    CHECK(!sw_set_theme(ui, "no-such-theme"));
    CHECK(sw_set_theme(ui, *want));
    CHECK(strcmp(sw_theme_name(ui), *want) == 0);
    sw_label(ui, "hello");
}

static void test_default_draw(const char *executable) {
    sw_app app = { .name = "Hello" };
    sw_ui ui;
    uint32_t pixels[120 * 60];

    CHECK(ui_init(&ui, &app));
    ui.width = 120;
    ui.height = 60;
    ui_render(&ui, pixels, 120, 60);
    CHECK(ui.arena && strcmp(ui.arena, "Hello") == 0);
    CHECK(pixels[0] == ui.theme->colors[sw_c.base_100]);
    CHECK(pixels[30 * 120 + 40] == ui.theme->colors[sw_c.base_200]);
    ui_free(&ui);

    app.name = NULL;
    CHECK(ui_init(&ui, &app));
    CHECK(ui.name && strcmp(ui.name, executable) == 0);
    ui_free(&ui);
}

static void test_theme_switch(void) {
    const char *want = "light";
    sw_app app = { .draw = theme_switch_draw, .state = &want };
    sw_ui ui;
    uint32_t pixels[40 * 30];

    CHECK(ui_init(&ui, &app));
    ui.width = 40;
    ui.height = 30;
    ui_render(&ui, pixels, 40, 30);
    CHECK(pixels[0] == theme_find("dark")->colors[sw_c.base_100]);
    CHECK(ui.acted); /* asks for the next frame */
    ui_render(&ui, pixels, 40, 30);
    CHECK(pixels[0] == theme_find("light")->colors[sw_c.base_100]);
    CHECK(!ui.acted); /* already light: no more frames */
    ui_free(&ui);

    CHECK(strcmp(sw_theme_at(0), "dark") == 0);
    CHECK(sw_theme_at(29) && !sw_theme_at(30) && !sw_theme_at(-1));
}

/* sw_next_theme and sw_prev_theme step through the built-in themes and wrap,
 * and a custom theme goes to the first or the last. Each frame records the
 * name it switched to. */
static void next_theme_draw(sw_ui *ui, void *data) {
    const char **got = data;
    *got = sw_next_theme(ui);
    CHECK(strcmp(sw_theme_name(ui), *got) == 0);
}

static void prev_theme_draw(sw_ui *ui, void *data) {
    const char **got = data;
    *got = sw_prev_theme(ui);
    CHECK(strcmp(sw_theme_name(ui), *got) == 0);
}

static void check_theme_steps(void (*draw)(sw_ui *, void *), int step) {
    const char *got = NULL;
    sw_app app = { .draw = draw, .state = &got };
    sw_ui ui;
    uint32_t pixels[8 * 8];
    int count = 0;

    while (sw_theme_at(count)) {
        count++;
    }
    CHECK(ui_init(&ui, &app));
    ui.width = 8;
    ui.height = 8;
    for (int i = 1; i <= count; i++) { /* starts on dark, theme 0 */
        ui_render(&ui, pixels, 8, 8);
        int want = (count + i * step) % count;
        CHECK(strcmp(got, sw_theme_at(want)) == 0);
    }
    ui_free(&ui);

    static const sw_theme custom = { .name = NULL, .radius = 4 };
    app.custom_theme = &custom;
    CHECK(ui_init(&ui, &app));
    ui.width = 8;
    ui.height = 8;
    ui_render(&ui, pixels, 8, 8);
    CHECK(strcmp(got, sw_theme_at(step > 0 ? 0 : count - 1)) == 0);
    ui_free(&ui);
}

static void test_next_theme(void) {
    check_theme_steps(next_theme_draw, 1);
    check_theme_steps(prev_theme_draw, -1);
}

/* Every theme's text is readable on the backgrounds it's used on: 4.5 for
 * body text (WCAG AA), 3 for muted text, and for the bold, short labels on
 * coloured buttons and badges. */
static void test_theme_contrast(void) {
    static const struct {
        sw_color bg, fg;
        float min;
    } pairs[] = {
        { sw_c.base_100, sw_c.base_content, 4.5f },
        { sw_c.base_200, sw_c.base_content, 4.5f },
        { sw_c.base_300, sw_c.base_content, 3 },
        { sw_c.base_100, sw_c.muted, 3 },
        { sw_c.base_200, sw_c.muted, 3 },
        { sw_c.primary, sw_c.primary_content, 3 },
        { sw_c.secondary, sw_c.secondary_content, 3 },
        { sw_c.accent, sw_c.accent_content, 3 },
        { sw_c.neutral, sw_c.neutral_content, 3 },
        { sw_c.info, sw_c.info_content, 3 },
        { sw_c.success, sw_c.success_content, 3 },
        { sw_c.warning, sw_c.warning_content, 3 },
        { sw_c.error, sw_c.error_content, 3 },
    };
    const sw_theme *t;

    for (int i = 0; (t = theme_at(i)); i++) {
        for (size_t p = 0; p < sizeof pairs / sizeof pairs[0]; p++) {
            float c =
                sw__contrast(t->colors[pairs[p].bg], t->colors[pairs[p].fg]);
            if (c < pairs[p].min) {
                fprintf(stderr,
                        "theme %s: colours %d on %d have contrast %.2f, under "
                        "%.1f\n",
                        t->name, (int)pairs[p].fg, (int)pairs[p].bg, (double)c,
                        (double)pairs[p].min);
                failures++;
            }
        }
    }
}

/* Buttons and full-width labels with their text left, centred and right. */
static void align_draw(sw_ui *ui, void *data) {
    (void)data;
    sw_div(ui, sw_s.gap(1)) {
        sw_btn(ui, "Left", sw_s.text.left, sw_s.ghost);
        sw_btn(ui, "Centre", sw_s.ghost);
        sw_btn(ui, "Right", sw_s.text.right, sw_s.ghost);
        sw_label(ui, "left");
        sw_label(ui, "centre", sw_s.text.center);
        sw_label(ui, "right", sw_s.text.right);
    }
}

static void dotted_graph_draw(sw_ui *ui, void *data) {
    (void)data;
    float sparse[] = { -5, NAN, 1, 25, 50, 75, 120 };
    float dense[128] = { 0 };
    dense[1] = 100;
    dense[127] = 50;
    sw_graph(ui, sparse, 7, sw_s.dotted, sw_s.bg.accent, sw_s.w_full,
             sw_s.h(6));
    sw_graph(ui, dense, 128, sw_s.dotted, sw_s.w_full, sw_s.h(6));
    sw_graph(ui, NULL, 0, sw_s.dotted, sw_s.h_px(1));
    sw_graph(ui, dense + 1, 1, sw_s.dotted, sw_s.w_px(1), sw_s.h_px(1));
}

/* A long decaying tone (reduced to min/max pairs), and a short one (fewer
 * samples than columns), around their centre lines. */
static void waveform_draw(sw_ui *ui, void *data) {
    (void)data;
    static float tone[20000], few[40];
    for (int i = 0; i < 20000; i++) {
        tone[i] = sinf((float)i * 0.05f) * expf(-(float)i / 6000);
    }
    for (int i = 0; i < 40; i++) {
        few[i] = (float)((i % 8) - 4) / 4;
    }
    sw_div(ui, sw_s.p(2), sw_s.bg.base_200, sw_s.rounded.lg) {
        sw_waveform(ui, tone, 20000, sw_s.w_full, sw_s.h(15));
        sw_waveform(ui, few, 40, sw_s.bg.accent);
        sw_waveform(ui, few, 40, sw_s.dotted, sw_s.bg.accent);
        sw_waveform(ui, few, 40, sw_s.filled, sw_s.bg.accent);
        sw_waveform(ui, few, 40, sw_s.dotted, sw_s.filled, sw_s.bg.accent);
    }
}

/* A custom drawing sees the final physical size and its own copy of data. */
static void paint_sample(const sw_canvas *canvas, const void *data,
                         size_t bytes) {
    CHECK(canvas->width == 96 && canvas->height == 15);
    CHECK(bytes == sizeof(long double));
    CHECK(*(const long double *)data == 42);
    sw_canvas_fill(canvas, (sw_rect){ -1, -1, 100, 18 }, canvas->color);
}

static void custom_draw(sw_ui *ui, void *data) {
    sw_rect bounds = sw_window_rect(ui);
    CHECK(bounds.x == 0 && bounds.y == 0 && bounds.w == 80 && bounds.h == 40);
    long double *sample = data;
    sw_drawing drawing = { 4, 10, paint_sample, sample, sizeof *sample };
    sw_custom(ui, &drawing, sw_s.w_full, sw_s.bg.accent);
    *sample = 0;
}

static void test_custom(void) {
    long double sample = 42;
    sw_app app = { .draw = custom_draw, .state = &sample };
    sw_ui ui;
    CHECK(ui_init(&ui, &app));
    ui.width = 80;
    ui.height = 40;
    ui_set_scale(&ui, 180);
    uint32_t pixels[120 * 60];
    ui_render(&ui, pixels, 120, 60);
    CHECK(sample == 0);
    for (int y = 0; y < 60; y++) {
        for (int x = 0; x < 120; x++) {
            bool inside = x >= 12 && x < 108 && y >= 12 && y < 27;
            CHECK(pixels[y * 120 + x] ==
                  ui.theme->colors[inside ? sw_c.accent : sw_c.base_100]);
        }
    }
    ui_free(&ui);
}

struct cache_state {
    uint32_t parent, child;
    int gap;
};

static void cache_draw(sw_ui *ui, void *data) {
    struct cache_state *s = data;
    sw_div(ui, sw_s.cache(s->parent), sw_s.gap_px(s->gap), sw_s.p(1),
           sw_s.rounded.md, s->parent ? sw_s.bg.base_300 : sw_s.bg.base_200) {
        sw_div(ui, sw_s.flex_row, sw_s.cache(s->child), sw_s.bg.primary,
               sw_s.rounded.sm) {
            sw_btn(ui, s->child ? "New" : "Old", sw_s.w(18));
        }
        sw_div(ui, sw_s.flex_row, sw_s.cache(0)) {
            sw_label(ui, "Still");
        }
    }
}

struct identity_state {
    bool banner;
    int items[2], clicked;
};

static void identity_draw(sw_ui *ui, void *data) {
    struct identity_state *s = data;
    if (s->banner) {
        sw_label(ui, "New");
        if (sw_btn(ui, "Action"))
            s->clicked = -1;
    }
    if (sw_btn(ui, s->banner ? "Changed" : "Action"))
        s->clicked = -2;
    for (int i = 0; i < 2; i++) {
        sw_key(ui, s->items[i]) {
            sw_div(ui, sw_s.flex_row) {
                sw_key(ui, 0) {
                    if (sw_btn(ui, "Action"))
                        s->clicked = s->items[i];
                }
            }
        }
    }
    for (int i = 0; i < 2; i++)
        sw_btn_with(ui, "Repeated", NULL, 0);
    /* Grow the occurrence table, then reuse it on the next frame. */
    for (int i = 0; i < 80; i++) {
        sw_key(ui, 100 + i) {
        }
    }
}

struct button_state {
    bool disabled, clicked;
};

static void button_draw(sw_ui *ui, void *data) {
    struct button_state *s = data;
    sw_div(ui, sw_s.flex_row, sw_s.cache(0)) {
        s->clicked =
            sw_btn(ui, "Drink", sw_s.primary, sw_s.disabled(s->disabled));
    }
}

static void inactive_draw(sw_ui *ui, void *data) {
    sw_backdrop(ui, button_draw, data);
}

static void test_disabled(void) {
    struct button_state state = { 0 };
    sw_app app = { .draw = button_draw, .state = &state };
    sw_ui ui;
    CHECK(ui_init(&ui, &app));
    enum { W = 120, H = 60 };
    ui.width = W;
    ui.height = H;
    uint32_t pixels[W * H], enabled[W * H], muted[W * H];
    struct frame_cache cache = { 0 };
    ui_render_cached(&ui, pixels, W, H, &cache);
    uint64_t id = ui_widget_at(&ui, 16, 16);
    CHECK(id != UI_NO_WIDGET);
    struct layout_node before = ui.layout[2];
    memcpy(enabled, pixels, sizeof pixels);

    /* Disable between release and draw, without changing the cache version. */
    ui.released = id;
    state.disabled = true;
    ui_render_cached(&ui, pixels, W, H, &cache);
    CHECK(!state.clicked && !ui.acted && !ui.last_hit_count);
    CHECK(ui.layout[2].width == before.width &&
          ui.layout[2].height == before.height);
    CHECK(memcmp(enabled, pixels, sizeof pixels));
    memcpy(muted, pixels, sizeof pixels);
    ui.pointer_inside = true;
    ui.pointer_x = ui.pointer_y = 16;
    ui.pressed = id;
    ui_render(&ui, pixels, W, H);
    CHECK(ui.pressed == UI_NO_WIDGET && !state.clicked);
    CHECK(!memcmp(muted, pixels, sizeof pixels));

    state.disabled = false;
    ui_render(&ui, pixels, W, H);
    CHECK(!state.clicked && ui_widget_at(&ui, 16, 16) == id);
    ui.released = id;
    ui_render(&ui, pixels, W, H);
    CHECK(state.clicked && ui.acted);

    app.draw = inactive_draw;
    ui.released = ui.pressed = id;
    ui_render_cached(&ui, pixels, W, H, &cache);
    CHECK(!state.clicked && !ui.acted && !ui.last_hit_count);
    CHECK(!ui.pressed && !ui.released);
    app.draw = button_draw;
    ui_render_cached(&ui, pixels, W, H, &cache);
    CHECK(!state.clicked && ui_widget_at(&ui, 16, 16) == id);
    free(cache.nodes);
    ui_free(&ui);
}

static void test_identity(void) {
    struct identity_state state = { .items = { 1, 2 } };
    sw_app app = { .draw = identity_draw, .state = &state };
    sw_ui ui;
    CHECK(ui_init(&ui, &app));
    enum { W = 160, H = 320 };
    uint32_t pixels[W * H];
    ui.width = W;
    ui.height = H;
    ui_render(&ui, pixels, W, H);
    CHECK(ui.last_hit_count == 5 && ui.count == 8);
    uint64_t action = ui_widget_at(&ui, 16, 16);
    uint64_t first = ui.last_hits[1].id, second = ui.last_hits[2].id;
    uint64_t repeated = ui.last_hits[4].id;
    CHECK(action != UI_NO_WIDGET && first != second);
    CHECK(repeated != ui.last_hits[3].id);
    ui.released = action;
    state.banner = true;
    ui_render(&ui, pixels, W, H);
    CHECK(state.clicked == -2 && ui.last_hits[1].id == action);
    CHECK(ui.last_hits[5].id == repeated);
    state.clicked = 0;
    ui.pressed = first;
    state.items[0] = 2;
    state.items[1] = 1;
    ui_render(&ui, pixels, W, H);
    CHECK(ui.pressed == first && ui.last_hits[2].id == second &&
          ui.last_hits[3].id == first);
    /* Reorder again after release but before draw consumes the click. */
    ui.pressed = UI_NO_WIDGET;
    ui.released = first;
    state.items[0] = 1;
    state.items[1] = 2;
    ui_render(&ui, pixels, W, H);
    CHECK(state.clicked == 1);
    state.clicked = 0;
    ui.released = first;
    ui.pressed = second;
    state.items[0] = 3;
    state.items[1] = 4;
    ui_render(&ui, pixels, W, H);
    CHECK(!state.clicked && !ui.acted && ui.pressed == UI_NO_WIDGET);
    ui_free(&ui);
}

struct fields {
    char text[2][12];
    int debounce;
    bool changed[2], submitted[2], reverse, hide;
};

static void fields_draw(sw_ui *ui, void *data) {
    struct fields *f = data;
    for (int i = 0; i < 2; i++) {
        int k = i ^ f->reverse;
        if (f->hide && !k)
            continue;
        sw_key(ui, k) {
            f->changed[k] = sw_input(ui, f->text[k], sizeof f->text[k],
                                     sw_s.w(18), sw_s.debounce(f->debounce));
            f->submitted[k] = sw_input_submitted(ui);
        }
    }
}

static void test_debounce(void) {
    struct fields f = { .debounce = 300 };
    sw_app app = { .draw = fields_draw, .state = &f };
    sw_ui ui;
    CHECK(ui_init(&ui, &app));
    enum { W = 96, H = 100 };
    ui.width = W;
    ui.height = H;
    uint32_t pixels[W * H];
    ui_render(&ui, pixels, W, H);
    ui_tab(&ui, false);
    for (int i = 0; i < 4; i++) {
        ui.frame_ms = i * 70;
        ui_edit(&ui, (struct edit_event){ .text = { "swan"[i] } });
        ui_render(&ui, pixels, W, H);
        CHECK(!strncmp(f.text[0], "swan", i + 1));
        CHECK(!f.changed[0] && ui.debounce_at == ui.frame_ms + 300);
    }

    /* Two fields with distinct deadlines, even across reordering and blur. */
    ui_tab(&ui, false);
    f.reverse = true;
    ui.frame_ms = 260;
    ui_edit(&ui, (struct edit_event){ .paste = strdup("a") });
    ui_render(&ui, pixels, W, H);
    CHECK(!strcmp(f.text[1], "a") && !f.changed[1] && ui.debounce_at == 510);
    ui.frame_ms = 509;
    ui_render(&ui, pixels, W, H);
    CHECK(!f.changed[0] && !f.changed[1] && ui.debounce_at == 510);
    ui.frame_ms++;
    ui_render(&ui, pixels, W, H);
    CHECK(f.changed[0] && !f.changed[1] && ui.acted && ui.debounce_at == 560);
    ui_render(&ui, pixels, W, H);
    CHECK(!f.changed[0] && !f.changed[1] && !ui.acted);

    /* An edit at expiry takes precedence. Undo restarts the deadline. */
    ui.frame_ms = 560;
    ui_edit(&ui, (struct edit_event){ .text = "b" });
    ui_render(&ui, pixels, W, H);
    CHECK(!f.changed[1] && ui.debounce_at == 860);
    ui.frame_ms = 600;
    ui_edit(&ui, (struct edit_event){ .op = EDIT_UNDO });
    ui_render(&ui, pixels, W, H);
    CHECK(!strcmp(f.text[1], "a") && !f.changed[1] && ui.debounce_at == 900);

    /* Enter flushes once. A submission on its own isn't an edit. */
    ui_edit(&ui, (struct edit_event){ .op = EDIT_SUBMIT });
    ui_render(&ui, pixels, W, H);
    CHECK(f.changed[1] && f.submitted[1] && !ui.debounce_at);
    ui_edit(&ui, (struct edit_event){ .op = EDIT_SUBMIT });
    ui_render(&ui, pixels, W, H);
    CHECK(!f.changed[1] && f.submitted[1]);
    ui_edit(&ui, (struct edit_event){ .op = EDIT_BACKSPACE });
    ui_render(&ui, pixels, W, H);
    CHECK(!f.text[1][0] && f.changed[1] && !ui.debounce_at);

    ui_tab(&ui, false);
    ui_edit(&ui, (struct edit_event){ .text = "!" });
    ui_render(&ui, pixels, W, H);
    CHECK(!f.changed[0] && ui.debounce_at == 900);
    ui.frame_ms = 900;
    ui_edit(&ui, (struct edit_event){ .op = EDIT_SUBMIT });
    ui_render(&ui, pixels, W, H);
    CHECK(f.changed[0] && f.submitted[0] && !ui.debounce_at);

    /* Removing the edited field drops its pending change. */
    ui_edit(&ui, (struct edit_event){ .text = "!" });
    ui_render(&ui, pixels, W, H);
    CHECK(!f.changed[0] && ui.debounce_at == 1200);
    f.hide = true;
    ui_render(&ui, pixels, W, H);
    CHECK(!ui.debounce_at);
    f.hide = false;
    ui.frame_ms = 1300;
    ui_render(&ui, pixels, W, H);
    CHECK(!f.changed[0] && !ui.debounce_at);
    ui_free(&ui);
}

static bool copy_test(void *data, uint32_t serial, const char *text,
                      size_t len) {
    CHECK(serial == 7);
    CHECK(len == 2 && !memcmp(text, "é", 2));
    *(bool *)data = true;
    return true;
}

struct focus_fields {
    char text[4][16];
    bool hide_all;
};

static void hidden_fields(sw_ui *ui, void *data) {
    struct focus_fields *fields = data;
    char (*text)[16] = fields->text;
    sw_input(ui, text[0], 16, sw_s.autofocus, sw_s.invisible(true));
    sw_input(ui, text[1], 16, sw_s.invisible(true), sw_s.autofocus);
    sw_div(ui, sw_s.invisible(true)) {
        sw_textarea(ui, text[2], 16, sw_s.autofocus);
    }
    if (!fields->hide_all)
        sw_textarea(ui, text[3], 16, sw_s.autofocus);
}

static void test_hidden_fields(void) {
    struct focus_fields fields = { 0 };
    sw_app app = {
        .draw = hidden_fields, .state = &fields, .width = 300, .height = 400
    };
    uint32_t pixels[300 * 400];
    sw_ui ui;
    CHECK(ui_init(&ui, &app));
    ui_render(&ui, pixels, 300, 400);
    ui_edit(&ui, (struct edit_event){ .text = "x" });
    ui_render(&ui, pixels, 300, 400);
    CHECK(!strcmp(fields.text[3], "x"));
    ui.focus = UI_NO_WIDGET; /* Escape */
    ui_render(&ui, pixels, 300, 400);
    CHECK(!ui.focus);
    ui_free(&ui);
    fields.hide_all = true;
    CHECK(ui_init(&ui, &app));
    ui_render(&ui, pixels, 300, 400);
    CHECK(!ui.focus);
    ui_free(&ui);
}

static void autofocus_draw(sw_ui *ui, void *data) {
    char (*text)[16] = data;
    sw_input(ui, text[0], 16);
    sw_input(ui, text[1], 16, sw_s.autofocus);
    sw_input(ui, text[2], 16, sw_s.autofocus);
}

static void inactive_fields(sw_ui *ui, void *data) {
    sw_backdrop(ui, autofocus_draw, data);
}

static void test_autofocus(void) {
    char text[3][16] = { "", "ca", "" };
    sw_app app = { .draw = autofocus_draw, .state = text };
    sw_ui ui;
    CHECK(ui_init(&ui, &app));
    sw__fit(&ui);
    CHECK(!ui.focus);
    uint32_t *pixels = calloc((size_t)ui.width * ui.height, sizeof *pixels);
    CHECK(pixels);
    ui_render(&ui, pixels, ui.width, ui.height);
    CHECK(ui.focus && ui.focus == ui.last_hits[1].id);
    ui_edit(&ui, (struct edit_event){ .text = "l" });
    ui_render(&ui, pixels, ui.width, ui.height);
    CHECK(!strcmp(text[1], "cal"));
    ui_tab(&ui, false);
    ui_render(&ui, pixels, ui.width, ui.height);
    CHECK(ui.focus == ui.last_hits[2].id);
    ui_edit(&ui, (struct edit_event){ .text = "x" });
    app.draw = inactive_fields;
    ui_render(&ui, pixels, ui.width, ui.height);
    CHECK(!ui.focus && !ui.has_inputs && !ui.last_hit_count);
    CHECK(!text[2][0]);
    app.draw = autofocus_draw;
    ui_render(&ui, pixels, ui.width, ui.height);
    CHECK(ui.has_inputs && !text[2][0]);
    ui_tab(&ui, false);
    CHECK(ui.focus);
    ui.focus = UI_NO_WIDGET; /* Escape */
    ui_render(&ui, pixels, ui.width, ui.height);
    CHECK(!ui.focus);
    free(pixels);
    ui_free(&ui);
}

static void test_fields(void) {
    struct fields f = { .text = { "ab", "old" } };
    sw_app app = { .draw = fields_draw, .state = &f };
    sw_ui ui;
    CHECK(ui_init(&ui, &app));
    enum { W = 132, H = 144 };
    ui.width = 88;
    ui.height = 96;
    ui_set_scale(&ui, 180);
    uint32_t pixels[W * H];
    ui_render(&ui, pixels, W, H);
    uint64_t first = ui_widget_at(&ui, 24, 22);
    CHECK(first && ui.has_inputs && !ui.focus);
    struct hit h = ui.last_hits[0];
    ui_point(&ui, first, (int)(h.x + h.inset + h.advance + 0.5f), 0, false);
    ui_edit(&ui, (struct edit_event){ .text = "é" });
    f.reverse = true;
    ui_render(&ui, pixels, W, H);
    CHECK(!strcmp(f.text[0], "aéb") && ui.focus == first);
    CHECK(f.changed[0] && !f.changed[1] && ui.acted);
    ui_edit(&ui, (struct edit_event){ .op = EDIT_LEFT, .shift = true });
    ui_render(&ui, pixels, W, H);
    CHECK(ui.editor.anchor == 3 && ui.editor.cursor == 1 && !ui.acted);
    bool copied = false;
    ui.copy_selection = copy_test;
    ui.clipboard = &copied;
    ui_edit(&ui, (struct edit_event){ .op = EDIT_CUT, .serial = 7 });
    ui_edit(&ui, (struct edit_event){ .op = EDIT_SUBMIT });
    ui_tab(&ui, false);
    ui_edit(&ui, (struct edit_event){ .text = "z" });
    ui_render(&ui, pixels, W, H);
    CHECK(copied && !strcmp(f.text[0], "ab") && !strcmp(f.text[1], "z"));
    CHECK(f.changed[0] && f.submitted[0] && f.changed[1] && !f.submitted[1]);
    ui_tab(&ui, true);
    ui_edit(&ui, (struct edit_event){ .text = "é" });
    ui_edit(&ui, (struct edit_event){ .text = "水" });
    ui_edit(&ui, (struct edit_event){ .op = EDIT_BACKSPACE });
    ui_render(&ui, pixels, W, H);
    CHECK(!strcmp(f.text[0], "é") && !f.submitted[0]);
    ui_edit(&ui, (struct edit_event){ .op = EDIT_HOME });
    ui_edit(&ui, (struct edit_event){ .op = EDIT_DELETE });
    for (int i = 0; i < 10; i++)
        ui_edit(&ui, (struct edit_event){ .text = "a" });
    ui_edit(&ui, (struct edit_event){ .text = "é" });
    ui_render(&ui, pixels, W, H);
    CHECK(!strcmp(f.text[0], "aaaaaaaaaa") && ui.editor.scroll > 0);
    ui_edit(&ui, (struct edit_event){ .text = "b" });
    ui_render(&ui, pixels, W, H);
    CHECK(!strcmp(f.text[0], "aaaaaaaaaab"));
    ui_edit(&ui, (struct edit_event){ .text = "c" });
    ui_render(&ui, pixels, W, H);
    CHECK(!f.changed[0] && !ui.acted);
    /* The app can clear the string between frames. */
    f.text[0][0] = 0;
    ui_edit(&ui, (struct edit_event){ .op = EDIT_BACKSPACE });
    ui_render(&ui, pixels, W, H);
    CHECK(!ui.editor.cursor && !ui.editor.scroll && !ui.acted);
    ui_edit(&ui, (struct edit_event){ .paste = strdup("0123456789é") });
    ui_render(&ui, pixels, W, H);
    CHECK(!strcmp(f.text[0], "0123456789"));
    ui_edit(&ui, (struct edit_event){ .op = EDIT_ALL });
    ui_edit(&ui, (struct edit_event){ .op = EDIT_DELETE });
    ui_render(&ui, pixels, W, H);
    CHECK(!f.text[0][0]);
    f.hide = true;
    ui_edit(&ui, (struct edit_event){ .text = "x" });
    ui_render(&ui, pixels, W, H);
    CHECK(!ui.focus && !ui.acted && !strcmp(f.text[1], "z"));
    f.hide = false;
    ui_render(&ui, pixels, W, H);
    CHECK(!f.text[0][0]);
    ui_free(&ui);
}

/* A field of 5 letters, and what the app does after it. */
struct keypad {
    char text[8];
    int changes;
    void (*then)(sw_ui *ui, struct keypad *k);
    sw_style style;
    bool selects; /* on every frame */
    sw_selection seen;
};

static void keypad_draw(sw_ui *ui, void *data) {
    struct keypad *k = data;
    k->changes += sw_input(ui, k->text, sizeof k->text, k->style);
    if (k->selects)
        sw_input_select(ui, 100, 100);
    void (*then)(sw_ui *, struct keypad *) = k->then;
    k->then = NULL;
    if (then)
        then(ui, k);
    k->seen = sw_input_selection(ui);
    sw_space(ui, 10, 10);
}

static void insert_pi(sw_ui *ui, struct keypad *k) {
    (void)k;
    sw_input_insert(ui, "\u03c0");
}

static void insert_line(sw_ui *ui, struct keypad *k) {
    (void)k;
    sw_input_insert(ui, "1\n2");
}

static void insert_long(sw_ui *ui, struct keypad *k) {
    (void)k;
    sw_input_insert(ui, "123456789");
}

static void backspace(sw_ui *ui, struct keypad *k) {
    (void)k;
    sw_input_backspace(ui);
}

static void delete_some(sw_ui *ui, struct keypad *k) {
    (void)k;
    sw_input_select(ui, 1, 3);
    sw_input_insert(ui, "");
}

static void insert_pair(sw_ui *ui, struct keypad *k) {
    (void)k;
    sw_input_insert(ui, "()");
    sw_input_select(ui, 1, 1);
}

static void replace_text(sw_ui *ui, struct keypad *k) {
    strcpy(k->text, "abcdef");
    sw_input_select(ui, 4, 5);
}

/* A drawing that settles as the window's do. */
static void keypad_do(sw_ui *ui, struct keypad *k,
                      void (*then)(sw_ui *, struct keypad *)) {
    static uint32_t pixels[90 * 80];

    k->then = then;
    k->changes = 0;
    ui_render_settled(ui, pixels, 90, 80, NULL);
    CHECK(!ui->acted && (k->selects || !ui->event_count));
}

static void test_typing(void) {
    struct keypad k = { .text = "ab", .style = SW_STYLE() };
    sw_app app = { .draw = keypad_draw, .state = &k };
    sw_ui ui;
    CHECK(ui_init(&ui, &app));
    ui.width = 90;
    ui.height = 80;
    keypad_do(&ui, &k, NULL);
    CHECK(!ui.focus);

    /* Typing gives it the focus, and is an edit in the next frame. */
    keypad_do(&ui, &k, insert_pi);
    CHECK(!strcmp(k.text, "\u03c0ab") && k.changes == 1);
    CHECK(k.seen.focused && k.seen.caret == 2);
    ui.focus = UI_NO_WIDGET; /* a button was pressed */
    keypad_do(&ui, &k, NULL);
    keypad_do(&ui, &k, insert_line);
    CHECK(!strcmp(k.text, "\u03c01ab") && k.seen.caret == 3);
    keypad_do(&ui, &k, backspace);
    keypad_do(&ui, &k, backspace);
    CHECK(!strcmp(k.text, "ab") && k.seen.focused);
    keypad_do(&ui, &k, backspace);
    CHECK(!strcmp(k.text, "ab") && !k.changes);

    /* As much as fits. Undo takes back one key after another. */
    keypad_do(&ui, &k, insert_long);
    CHECK(!strcmp(k.text, "12345ab"));
    ui_edit(&ui, (struct edit_event){ .op = EDIT_UNDO });
    keypad_do(&ui, &k, NULL);
    CHECK(!strcmp(k.text, "ab"));

    /* What is selected, by the user or just now, makes way. */
    strcpy(k.text, "a12b");
    keypad_do(&ui, &k, delete_some);
    CHECK(!strcmp(k.text, "ab") && k.seen.caret == 1);
    keypad_do(&ui, &k, insert_pair);
    CHECK(!strcmp(k.text, "a()b") && k.seen.caret == 1);

    /* The app's own change, then a place that the old text didn't have. */
    keypad_do(&ui, &k, replace_text);
    CHECK(!strcmp(k.text, "abcdef") && !k.changes);
    CHECK(k.seen.start == 4 && k.seen.end == 5);
    strcpy(k.text, "x");
    keypad_do(&ui, &k, replace_text);
    CHECK(k.seen.start == 4 && k.seen.end == 5);

    /* Asking for the end on every frame doesn't draw for ever. */
    k.selects = true;
    keypad_do(&ui, &k, NULL);
    CHECK(k.seen.caret == 6);
    k.text[2] = 0;
    keypad_do(&ui, &k, NULL);
    CHECK(k.seen.caret == 2);
    ui_free(&ui);
}

/* The first and last columns of the text, from the left of the field. */
static void text_columns(sw_ui *ui, struct keypad *k, int *from, int *to) {
    static uint32_t pixels[116 * 80];
    uint32_t ink = ui->theme->colors[SW_BASE_CONTENT];

    *from = *to = -1;
    ui_render_settled(ui, pixels, 116, 80, NULL);
    const struct layout_node *l = &ui->layout[1];
    (void)k;
    for (int x = 0; x < (int)l->width; x++) {
        for (int y = 0; y < (int)l->height; y++) {
            if (pixels[((int)l->y + y) * 116 + (int)l->x + x] == ink) {
                *from = *from < 0 ? x : *from;
                *to = x;
            }
        }
    }
}

/* sw_s.px and sw_s.text, in a field 100 px wide. A letter is 8 px or so. */
static void test_field_styles(void) {
    struct keypad k = { .text = "[[[" };
    sw_app app = { .draw = keypad_draw, .state = &k };
    sw_ui ui;
    int from, to, from2, to2;
    CHECK(ui_init(&ui, &app));
    ui.width = 116;
    ui.height = 80;

    k.style = SW_STYLE(sw_s.ghost);
    text_columns(&ui, &k, &from, &to);
    k.style = SW_STYLE(sw_s.ghost, sw_s.px(0));
    text_columns(&ui, &k, &from2, &to2);
    CHECK(from - from2 == 12 && to - to2 == 12);
    CHECK(NEAR(ui.layout[1].height, SW_ROW_HEIGHT));

    /* The last [ is as far from the right as if it were on the left. */
    k.style = SW_STYLE(sw_s.ghost, sw_s.px(1), sw_s.text.right);
    text_columns(&ui, &k, &from2, &to2);
    CHECK(from2 - from == 100 - 4 - 24 - 12 && to2 - to == from2 - from);
    k.style = SW_STYLE(sw_s.ghost, sw_s.px(1), sw_s.text.center);
    text_columns(&ui, &k, &from2, &to2);
    CHECK(from2 - from == (100 - 24) / 2 - 12);

    /* A click finds its letter there, and the caret is in sight. */
    k.style = SW_STYLE(sw_s.ghost, sw_s.px(1), sw_s.text.right);
    text_columns(&ui, &k, &from2, &to2);
    const struct hit *h = &ui.last_hits[0];
    float advance = h->advance;
    ui_point(&ui, h->id, (int)(h->x + 96 - advance + 0.5f), 20, false);
    text_columns(&ui, &k, &from2, &to2);
    CHECK(k.seen.caret == 2);
    ui_edit(&ui, (struct edit_event){ .op = EDIT_END });
    text_columns(&ui, &k, &from2, &to2);
    CHECK(to2 == 95); /* the caret, inside the padding */

    /* py is around the text, and makes the field that much taller. */
    k.style = SW_STYLE(sw_s.py(3));
    text_columns(&ui, &k, &from2, &to2);
    float tall = ui.layout[1].height;
    k.style = SW_STYLE(sw_s.py(1));
    text_columns(&ui, &k, &from2, &to2);
    CHECK(NEAR(tall - ui.layout[1].height, 16));

    /* Too long, it ends at the right once the end is shown. */
    k.style = SW_STYLE(sw_s.ghost, sw_s.w_px(50), sw_s.px(1), sw_s.text.right);
    strcpy(k.text, "[[[[[[[");
    text_columns(&ui, &k, &from2, &to2);
    CHECK(ui.editor.scroll == 0);
    ui_edit(&ui, (struct edit_event){ .op = EDIT_END });
    text_columns(&ui, &k, &from2, &to2);
    CHECK(ui.editor.scroll > 0 && to2 == 45);
    ui_free(&ui);
}

/* A text area of 20 columns and 4 lines, after an input. */
struct note {
    char name[8], text[256];
    bool changed, submitted;
};

static void note_draw(sw_ui *ui, void *data) {
    struct note *n = data;
    sw_input(ui, n->name, sizeof n->name);
    n->changed = sw_textarea(ui, n->text, sizeof n->text, sw_s.h_px(90));
    n->submitted = sw_input_submitted(ui);
}

struct note_test {
    sw_ui ui;
    struct note note;
    uint32_t pixels[208 * 170];
};

static void note_do(struct note_test *t, struct edit_event event) {
    ui_edit(&t->ui, event);
    ui_render(&t->ui, t->pixels, 208, 170);
}

/* Is the caret at this byte, and what is selected this long? */
static bool at(const struct note_test *t, size_t cursor, size_t selected) {
    size_t a = t->ui.editor.anchor, c = t->ui.editor.cursor;
    bool ok = c == cursor && (a > c ? a - c : c - a) == selected;
    if (!ok)
        fprintf(stderr, "caret at %zu, anchor at %zu\n", c, a);
    return ok;
}

#define DO(...) note_do(&t, (struct edit_event){ __VA_ARGS__ })

static void test_textarea(void) {
    static struct note_test t;
    sw_app app = { .draw = note_draw, .state = &t.note };
    CHECK(ui_init(&t.ui, &app));
    sw_ui *ui = &t.ui;
    ui->width = 208;
    ui->height = 170;
    ui_render(ui, t.pixels, 208, 170);
    CHECK(ui->last_hit_count == 2 && ui->last_hits[1].many);
    struct hit h = ui->last_hits[1];
    CHECK(NEAR(h.h, 90) && h.room / 8 == 21);

    /* Enter starts a line, but in an input it submits. */
    ui_tab(ui, true);
    CHECK(ui->focus == h.id && ui_many_lines(ui));
    DO(.text = "a");
    DO(.op = EDIT_SUBMIT);
    CHECK(!strcmp(t.note.text, "a\n") && t.note.changed);
    CHECK(!t.note.submitted && at(&t, 2, 0));
    DO(.op = EDIT_SUBMIT, .far = true);
    CHECK(!strcmp(t.note.text, "a\n") && t.note.submitted);
    DO(.op = EDIT_BACKSPACE);
    CHECK(!strcmp(t.note.text, "a"));

    /*   0         1         2         3
     *   0123456789012345678901234567890123456789
     *   one two three four |five six seven|h\u00e9 */
    strcpy(t.note.text, "one two three four five six seven\nh\u00e9");
    DO(.op = EDIT_HOME, .far = true);
    CHECK(at(&t, 0, 0));
    DO(.op = EDIT_END);
    CHECK(at(&t, 18, 0)); /* before the space it broke at */
    DO(.op = EDIT_DOWN);
    CHECK(at(&t, 33, 0)); /* a shorter line */
    DO(.op = EDIT_DOWN);
    CHECK(at(&t, 37, 0));
    DO(.op = EDIT_UP);
    DO(.op = EDIT_UP);
    CHECK(at(&t, 18, 0)); /* and back to the column it came from */
    DO(.op = EDIT_RIGHT);
    CHECK(at(&t, 19, 0));
    DO(.op = EDIT_END);
    CHECK(at(&t, 33, 0));
    DO(.op = EDIT_HOME);
    CHECK(at(&t, 19, 0));
    DO(.op = EDIT_UP);
    CHECK(at(&t, 0, 0));
    DO(.op = EDIT_UP);
    CHECK(at(&t, 0, 0));
    DO(.op = EDIT_DOWN, .shift = true);
    CHECK(at(&t, 19, 19));
    DO(.op = EDIT_RIGHT, .far = true);
    CHECK(at(&t, 19, 0)); /* the end of what was selected */
    DO(.op = EDIT_END, .far = true);
    CHECK(at(&t, 37, 0));
    DO(.op = EDIT_DOWN);
    CHECK(at(&t, 37, 0));
    DO(.op = EDIT_LEFT, .far = true);
    CHECK(at(&t, 34, 0)); /* a whole word, letters above ASCII too */
    DO(.op = EDIT_BACKSPACE, .far = true);
    CHECK(!strcmp(t.note.text, "one two three four five six h\u00e9"));

    /* The mouse: the second line, fourth column, then drag to the first. */
    strcpy(t.note.text, "one two three four five six seven\nh\u00e9");
    ui_render(ui, t.pixels, 208, 170);
    h = ui->last_hits[1];
    int x = (int)(h.x + h.inset), y = (int)(h.y + h.top);
    ui_point(ui, h.id, x + 4 * 8, y + (int)(1.5f * h.line), false);
    ui_render(ui, t.pixels, 208, 170);
    CHECK(at(&t, 23, 0));
    ui_point(ui, h.id, x + 4 * 8, y - 50, true);
    ui_render(ui, t.pixels, 208, 170);
    CHECK(at(&t, 4, 19));
    ui_point(ui, h.id, x + 500, y + 500, false); /* past the end */
    ui_render(ui, t.pixels, 208, 170);
    CHECK(at(&t, 37, 0));

    /* The view follows the caret, but not once the wheel has moved it. */
    const struct layout_scroll *scroll = ui->layout[2].scroll;
    CHECK(scroll->max <= 0);
    for (int i = 0; i < 10; i++)
        DO(.op = EDIT_SUBMIT);
    scroll = ui->layout[2].scroll;
    CHECK(scroll->max > 100 && NEAR(scroll->offset, scroll->max));
    CHECK(ui->last_hits[1].room < h.room); /* beside the bar */
    ui->pointer_inside = true;
    ui->pointer_x = 50;
    ui->pointer_y = 100;
    CHECK(sw__scroll(ui, -1000));
    ui_render(ui, t.pixels, 208, 170);
    CHECK(NEAR(ui->layout[2].scroll->offset, 0));
    DO(.op = EDIT_LEFT);
    CHECK(ui->layout[2].scroll->offset > 50);
    size_t end = ui->editor.cursor;
    DO(.op = EDIT_UP, .far = true); /* a page: 90 px has 4 lines, less 1 */
    CHECK(at(&t, end - ui->last_hits[1].page, 0));
    DO(.op = EDIT_HOME, .far = true);
    CHECK(NEAR(ui->layout[2].scroll->offset, 0));

    /* Long words break, so that the caret is never out of sight. */
    memset(t.note.text, 'x', 50);
    t.note.text[50] = 0;
    DO(.op = EDIT_END, .far = true);
    CHECK(ui->layout[3].height > 3 * h.line);
    DO(.op = EDIT_UP);
    CHECK(at(&t, 29, 0));

    /* The app may shorten or change the text between frames. */
    strcpy(t.note.text, "\u00e9");
    DO(.op = EDIT_DOWN);
    CHECK(at(&t, 2, 0));
    DO(.op = EDIT_ALL);
    DO(.paste = ui_clean_paste("a\tb\r\nc\rd\x01\n", true));
    CHECK(!strcmp(t.note.text, "a\tb\nc\nd\n"));
    char *one = ui_clean_paste("a\tb\r\nc", false);
    CHECK(one && !strcmp(one, "a b"));
    free(one);
    CHECK(!ui_clean_paste("\nc", false));
    ui_free(ui);
}
#undef DO

/* Code: long lines, colours, tabs, and what an app does with a selection. */
struct code {
    char text[512], find[16];
    size_t from, to;
    bool select, focus, highlight, saved;
    sw_selection selection;
};

static void code_draw(sw_ui *ui, void *data) {
    struct code *c = data;
    sw_input(ui, c->find, sizeof c->find);
    sw_textarea(ui, c->text, sizeof c->text, sw_s.h_px(90),
                sw_s.whitespace_nowrap, sw_s.tab_size(4));
    if (c->select)
        sw_input_select(ui, c->from, c->to);
    if (c->focus)
        sw_input_focus(ui);
    c->select = c->focus = false;
    c->selection = sw_input_selection(ui);
    if (c->highlight) {
        sw_highlight(ui, 0, 2, sw_c.error);
        sw_highlight(ui, 3, 400, sw_c.success);
    }
    c->saved = sw_shortcut(ui, "Ctrl+S");
}

struct code_test {
    sw_ui ui;
    struct code code;
    uint32_t pixels[208 * 170];
};

static void code_do(struct code_test *t, struct edit_event event) {
    ui_edit(&t->ui, event);
    ui_render(&t->ui, t->pixels, 208, 170);
}

static bool has(const struct code_test *t, const char *text, size_t anchor,
                size_t cursor) {
    const struct editor *e = &t->ui.editor;
    bool ok = !strcmp(t->code.text, text) && e->anchor == anchor &&
              e->cursor == cursor;
    if (!ok)
        fprintf(stderr, "[%s] from %zu to %zu\n", t->code.text, e->anchor,
                e->cursor);
    return ok;
}

static int count_pixels(const struct code_test *t, uint32_t argb) {
    int count = 0;
    for (size_t i = 0; i < sizeof t->pixels / sizeof *t->pixels; i++)
        count += t->pixels[i] == argb;
    return count;
}

static void code_text(struct code_test *t, const char *text, size_t from,
                      size_t to) {
    strcpy(t->code.text, text);
    t->code.from = from;
    t->code.to = to;
    t->code.select = t->code.focus = true;
    ui_render(&t->ui, t->pixels, 208, 170);
    ui_render(&t->ui, t->pixels, 208, 170);
}

#define DO(...) code_do(&t, (struct edit_event){ __VA_ARGS__ })
#define UNDO DO(.op = EDIT_UNDO)
#define REDO DO(.op = EDIT_REDO)

static void test_undo(void) {
    static struct code_test t;
    sw_app app = { .draw = code_draw, .state = &t.code };
    CHECK(ui_init(&t.ui, &app));
    t.ui.width = 208;
    t.ui.height = 170;
    code_text(&t, "", 0, 0);
    UNDO;
    REDO;
    CHECK(has(&t, "", 0, 0));

    /* A word at a time. */
    for (const char *c = "one two"; *c; c++)
        DO(.text = { *c });
    UNDO;
    CHECK(has(&t, "one ", 4, 4));
    UNDO;
    CHECK(has(&t, "", 0, 0));
    UNDO;
    REDO;
    REDO;
    REDO;
    CHECK(has(&t, "one two", 7, 7));

    /* Deleting is one step, and brings back what was selected. */
    DO(.op = EDIT_BACKSPACE);
    DO(.op = EDIT_BACKSPACE);
    DO(.op = EDIT_BACKSPACE);
    UNDO;
    CHECK(has(&t, "one two", 7, 7));
    DO(.op = EDIT_HOME);
    DO(.op = EDIT_DELETE);
    DO(.op = EDIT_DELETE);
    CHECK(has(&t, "e two", 0, 0));
    UNDO;
    CHECK(has(&t, "one two", 0, 0));
    DO(.op = EDIT_ALL);
    DO(.text = "x");
    CHECK(has(&t, "x", 1, 1));
    UNDO;
    CHECK(has(&t, "one two", 0, 7));

    /* Something new forgets what was undone. */
    DO(.op = EDIT_END);
    DO(.text = "!");
    REDO;
    CHECK(has(&t, "one two!", 8, 8));

    /* A paste is a step of its own. */
    DO(.paste = ui_clean_paste("ab\ncd", true));
    DO(.text = "e");
    UNDO;
    CHECK(has(&t, "one two!ab\ncd", 13, 13));
    UNDO;
    CHECK(has(&t, "one two!", 8, 8));

    /* Each field has its own, and keeps it without the focus. */
    ui_tab(&t.ui, false);
    DO(.text = "f");
    UNDO;
    CHECK(!strcmp(t.code.find, "") && !strcmp(t.code.text, "one two!"));
    t.code.focus = true;
    ui_render(&t.ui, t.pixels, 208, 170);
    CHECK(has(&t, "one two!", 8, 8));
    UNDO;
    CHECK(has(&t, "one two", 7, 7));

    /* The app's own change can't be undone, nor can those before it. */
    code_text(&t, "new", 3, 3);
    UNDO;
    CHECK(has(&t, "new", 3, 3));

    /* Many, in and out of order. */
    for (int i = 0; i < 1500; i++)
        DO(.paste = ui_clean_paste(i % 2 ? "\u00e9\n" : "ab", true));
    CHECK(strlen(t.code.text) == sizeof t.code.text - 1);
    for (int i = 0; i < 1500; i++)
        UNDO;
    CHECK(!strcmp(t.code.text, "new"));
    ui_free(&t.ui);
}

static void test_code(void) {
    static struct code_test t;
    sw_app app = { .draw = code_draw, .state = &t.code };
    CHECK(ui_init(&t.ui, &app));
    sw_ui *ui = &t.ui;
    ui->width = 208;
    ui->height = 170;

    /* Tab indents with what is there: tabs, then spaces. */
    code_text(&t, "", 0, 0);
    CHECK(ui_indents(ui));
    DO(.op = EDIT_TAB);
    CHECK(has(&t, "\t", 1, 1));
    code_text(&t, "if:\n  a\n    b", 3, 3);
    DO(.op = EDIT_TAB);
    CHECK(has(&t, "if: \n  a\n    b", 4, 4));

    /* Enter keeps the indent, but not more than is before the caret. */
    code_text(&t, "\t a", 3, 3);
    DO(.op = EDIT_SUBMIT);
    CHECK(has(&t, "\t a\n\t ", 6, 6));
    UNDO;
    CHECK(has(&t, "\t a", 3, 3));
    DO(.op = EDIT_HOME);
    DO(.op = EDIT_SUBMIT);
    CHECK(has(&t, "\n\t a", 1, 1));

    /* Whole lines, in and out. An empty one stays so. */
    code_text(&t, "a\n\nb\nc", 0, 5);
    DO(.op = EDIT_TAB);
    CHECK(has(&t, "\ta\n\n\tb\nc", 0, 6));
    DO(.op = EDIT_TAB, .shift = true);
    CHECK(has(&t, "a\n\nb\nc", 0, 4));
    DO(.op = EDIT_TAB, .shift = true);
    CHECK(has(&t, "a\n\nb\nc", 0, 4));
    UNDO;
    CHECK(has(&t, "\ta\n\n\tb\nc", 0, 6));
    code_text(&t, "    ab", 5, 5);
    DO(.op = EDIT_TAB, .shift = true);
    CHECK(has(&t, "ab", 1, 1));
    code_text(&t, "    ab", 2, 2);
    DO(.op = EDIT_TAB, .shift = true);
    CHECK(has(&t, "ab", 0, 0));

    /* A line stays a line, a tab is 4 wide, and the view follows. */
    code_text(&t, "\tabcdefghij abcdefghij abcdefghij abcdefghij\nabcdefgh", 0,
              0);
    struct hit h = ui->last_hits[1];
    CHECK(h.tab == 4 && NEAR(h.inset, 12));
    int x = (int)(h.x + h.inset), y = (int)(h.y + h.top) + 2;
    ui_point(ui, h.id, x + 6 * 8, y, false);
    ui_render(ui, t.pixels, 208, 170);
    CHECK(ui->editor.cursor == 3);
    DO(.op = EDIT_DOWN);
    CHECK(ui->editor.cursor == 45 + 6);
    ui_point(ui, h.id, x + 8, y, false);
    ui_render(ui, t.pixels, 208, 170);
    CHECK(ui->editor.cursor == 0);
    ui_point(ui, h.id, x + 3 * 8, y, false);
    ui_render(ui, t.pixels, 208, 170);
    CHECK(ui->editor.cursor == 1);
    DO(.op = EDIT_END);
    CHECK(ui->editor.cursor == 44 && ui->last_hits[1].inset < -100);
    ui->pointer_inside = true;
    ui->pointer_x = 50;
    ui->pointer_y = 100;
    CHECK(sw__scroll_side(ui, -1000) && !sw__scroll_side(ui, -1));
    ui_render(ui, t.pixels, 208, 170);
    CHECK(NEAR(ui->last_hits[1].inset, 12));
    CHECK(sw__scroll_side(ui, 1000));
    ui_render(ui, t.pixels, 208, 170);
    DO(.op = EDIT_HOME);
    CHECK(NEAR(ui->last_hits[1].inset, 12));

    /* Held still past an edge, a drag goes on, faster from further out. */
    strcpy(t.code.text, "");
    for (int i = 0; i < 40; i++)
        strcat(t.code.text, "0123456789\n");
    t.code.focus = t.code.select = true;
    t.code.from = t.code.to = 0;
    ui_render(ui, t.pixels, 208, 170);
    h = ui->last_hits[1];
    ui->pointer_x = (int)(h.x + h.inset);
    ui->pointer_y = (int)(ui->layout[2].y + 40);
    CHECK(!ui_drag_text(ui));
    ui_render(ui, t.pixels, 208, 170);
    ui->pointer_y = (int)(ui->layout[2].y + ui->layout[2].height) + 1;
    size_t seen[4] = { ui->editor.cursor };
    for (int i = 1; i < 4; i++) {
        CHECK(ui_drag_text(ui));
        ui_render(ui, t.pixels, 208, 170);
        seen[i] = ui->editor.cursor;
    }
    CHECK(seen[2] == seen[1] + 11 && seen[3] == seen[2] + 11);
    CHECK(ui->editor.anchor == 0 && ui->layout[2].scroll->offset > 20);
    ui->pointer_y += 2000;
    CHECK(ui_drag_text(ui));
    ui_render(ui, t.pixels, 208, 170);
    size_t far = (ui->editor.cursor - seen[3]) / 11;
    CHECK(far >= 5 && far <= 11);
    for (int i = 0; i < 10; i++) {
        ui_drag_text(ui);
        ui_render(ui, t.pixels, 208, 170);
    }
    CHECK(ui->editor.cursor == 440);
    ui->pointer_y = -2000;
    for (int i = 0; i < 10; i++) {
        CHECK(ui_drag_text(ui));
        ui_render(ui, t.pixels, 208, 170);
    }
    CHECK(ui->editor.cursor == 0);
    CHECK(NEAR(ui->layout[2].scroll->offset, 0));

    /* Colours: past the end of the text is fine. */
    code_text(&t, "ab cd\nef", 0, 0);
    uint32_t red = ui->theme->colors[SW_ERROR];
    uint32_t green = ui->theme->colors[SW_SUCCESS];
    CHECK(!count_pixels(&t, red) && !count_pixels(&t, green));
    t.code.highlight = true;
    ui_render(ui, t.pixels, 208, 170);
    CHECK(count_pixels(&t, red) && count_pixels(&t, green));

    /* A selection is there without the focus, and stays inside the text. */
    t.code.from = 3;
    t.code.to = 500;
    t.code.select = true;
    ui_tab(ui, false);
    uint64_t find = ui->focus;
    ui_render(ui, t.pixels, 208, 170);
    CHECK(ui->focus == find && !t.code.selection.focused);
    CHECK(t.code.selection.start == 3 && t.code.selection.end == 8);
    CHECK(t.code.selection.caret == 8);

    /* Shortcuts: once each, and only with the right keys held. */
    ui_key(ui, UI_CTRL | UI_SHIFT, "S");
    ui_render(ui, t.pixels, 208, 170);
    CHECK(!t.code.saved);
    ui_key(ui, UI_CTRL, "s");
    ui_render(ui, t.pixels, 208, 170);
    CHECK(t.code.saved);
    ui_render(ui, t.pixels, 208, 170);
    CHECK(!t.code.saved);
    ui_free(ui);
}
#undef UNDO
#undef REDO
#undef DO

static void test_cache(void) {
    struct cache_state state = { .gap = 4 };
    sw_app app = { .draw = cache_draw, .state = &state };
    sw_ui ui;
    CHECK(ui_init(&ui, &app));
    ui.width = 160;
    ui.height = 120;
    enum { W = 240, H = 180 };
    uint32_t pixels[2][W * H], reference[W * H];
    struct frame_cache buffers[2] = { 0 };
    for (int i = 0; i < 12; i++) {
        int b = i == 1 || i == 4;
        struct frame_cache *c = &buffers[b];
        if (i == 3)
            state.child = 0x80000000u;
        if (i == 5)
            state.parent++;
        if (i == 6) {
            ui.pointer_inside = true;
            ui.pointer_x = 16;
            ui.pointer_y = 16;
        }
        if (i == 7)
            ui.pressed = ui_widget_at(&ui, 16, 16);
        if (i == 8)
            state.gap += 4;
        if (i == 9)
            ui_set_scale(&ui, 180);
        if (i == 10)
            ui.next_theme = theme_find("light");
        int w = ui.width * (int)ui.scale120 / 120,
            h = ui.height * (int)ui.scale120 / 120;
        ui_render_cached(&ui, pixels[b], w, h, c);
        CHECK(ui_widget_at(&ui, 16, 16) != UI_NO_WIDGET);
        if (i == 2 || i == 11) {
            CHECK(c->damage_count == 0);
        } else {
            CHECK(c->damage_count == 1);
            struct rect r = c->damage[0];
            if (i == 3 || i == 4 || i == 6 || i == 7) {
                CHECK(r.y == 12 && r.h < 60);
            } else if (i == 5) {
                CHECK(r.y == 8 && r.h > 60 && r.h < h);
            } else {
                CHECK(r.w == w && r.h == h);
            }
        }
        ui_render(&ui, reference, w, h);
        CHECK(!memcmp(reference, pixels[b], (size_t)w * h * sizeof *reference));
    }
    free(buffers[0].nodes);
    free(buffers[1].nodes);
    ui_free(&ui);
}

struct change_state {
    unsigned seed;
    int part[12];
    bool on;
    char text[16];
};

static int change_random(struct change_state *s, int below) {
    s->seed = s->seed * 1103515245u + 12345u;
    return (int)((s->seed >> 16) % (unsigned)below);
}

/* No cached div, and a part for each thing that can change by itself. */
static void change_draw(sw_ui *ui, void *data) {
    static const char *const words[] = { "one", "gjW", "\u2192\u2502",
                                         "a longer one" };
    static const sw_color colors[] = { SW_PRIMARY, SW_BASE_200, SW_ERROR,
                                       SW_BASE_CONTENT };
    struct change_state *s = data;
    const int *v = s->part;

    sw_label(ui, words[v[0]], sw_s.w(20), sw_s.h(5), sw_s.truncate);
    sw_label(ui, words[v[1]], sw_s.w(8), sw_s.h(5)); /* may stick out */
    sw_div(ui, sw_s.flex_row, sw_s.hover.bg.base_300) {
        sw_btn(ui, "press", sw_s.w(16));
        sw_btn(ui, words[v[2]], sw_s.w(16), sw_s.disabled(v[3] == 1));
        sw_checkbox(ui, "", &s->on);
    }
    sw_input(ui, s->text, sizeof s->text);
    sw_div(ui, sw_s.h(8), sw_s.p(1),
           v[4] % 2 ? sw_s.rounded.lg : sw_s.rounded.none, sw_s.bg.base_200) {
        sw_label(ui, "in a box");
    }
    sw_rect r = sw_space(ui, 100, 24);
    sw_clip(ui, r, v[5] * 4) {
        sw_fill(ui, (sw_rect){ 0, 0, 40 + 20 * v[6], 24 }, 6, colors[v[7]]);
        sw_line(ui, 4, 4, 90, 10 + (float)v[8], 2, sw_c.success);
    }
    sw_space(ui, 40, 12);
    sw_arc(ui, (sw_rect){ 0, 0, 12, 12 }, 2, 0, 0.2f * (float)(v[9] + 1),
           sw_c.primary);
    sw_fill(ui, (sw_rect){ 20 + (v[10] == 3 ? 60 : 0), 0, 12, 12 }, 0,
            colors[v[10]]); /* may leave its space */
    if (v[11] == 3)
        sw_label(ui, "more");
}

/* Whatever changes, what is painted over the last frame is the same as
 * painting it all, and the mouse on a button isn't the whole window. */
static void test_changes(void) {
    enum { W = 330, H = 450 };
    static uint32_t pixels[2][W * H], fresh[W * H];
    struct change_state s = { .seed = 7, .text = "text" };
    sw_app app = { .draw = change_draw, .state = &s };
    struct frame_cache caches[2] = { 0 };
    sw_ui ui;
    int parts = 0;

    CHECK(ui_init(&ui, &app));
    ui.width = 220;
    ui.height = 300;
    ui_set_scale(&ui, 180);
    ui.pointer_inside = true;
    for (int i = 0; i < 400; i++) {
        int b = change_random(&s, 3) == 0; /* as when one is still shown */
        switch (change_random(&s, 4)) {
        case 0:
            ui_move(&ui, (float)change_random(&s, 220),
                    (float)change_random(&s, 300));
            break;
        case 1:
            s.on = !s.on;
            break;
        default:
            s.part[change_random(&s, 12)] = change_random(&s, 4);
        }
        ui_render_settled(&ui, pixels[b], W, H, &caches[b]);
        parts += caches[b].damage_count &&
                 caches[b].damage[0].w * caches[b].damage[0].h < W * H;
        ui_render(&ui, fresh, W, H);
        CHECK(!memcmp(pixels[b], fresh, sizeof fresh));
    }
    CHECK(parts > 200);

    const struct layout_node *btn = &ui.layout[4];
    ui_move(&ui, btn->x + 4, btn->y + 4);
    s.part[11] = 0;
    ui_render_settled(&ui, pixels[0], W, H, &caches[0]);
    ui_move(&ui, 200, 290);
    ui_render_settled(&ui, pixels[0], W, H, &caches[0]);
    int area = 0;
    for (int i = 0; i < caches[0].damage_count; i++)
        area += caches[0].damage[i].w * caches[0].damage[i].h;
    CHECK(area > 0 && area < W * H / 3);
    free(caches[0].nodes);
    free(caches[1].nodes);
    ui_free(&ui);
}

static void mixed_draw(sw_ui *ui, void *data) {
    bool *on = data;
    sw_label(ui, *on ? "Live" : "Idle");
    sw_div(ui, sw_s.flex_row, sw_s.cache(0), sw_s.w(24), sw_s.h(6)) {
        sw_rect r = sw_space(ui, 96, 24);
        sw_clip(ui, r, 6) {
            sw_fill(ui, r, 0, sw_c.primary);
            sw_text(ui, 4, 2, "Cached", sw_c.primary_content);
        }
    }
}

static void test_mixed_cache(void) {
    bool on = false;
    sw_app app = { .draw = mixed_draw, .state = &on };
    sw_ui ui;
    CHECK(ui_init(&ui, &app));
    ui.width = 160;
    ui.height = 120;
    uint32_t pixels[160 * 120], reference[160 * 120];
    struct frame_cache c = { 0 };
    ui_render_cached(&ui, pixels, 160, 120, &c);
    on = true;
    ui_render_cached(&ui, pixels, 160, 120, &c);
    CHECK(c.damage_count == 1 && c.damage[0].h < 40);
    ui_render(&ui, reference, 160, 120);
    CHECK(!memcmp(reference, pixels, sizeof reference));
    free(c.nodes);
    ui_free(&ui);
}

struct list_state {
    int count, key, clicked;
};

static void list_draw(sw_ui *ui, void *data) {
    struct list_state *list = data;
    sw_div(ui, sw_s.h(2)) {
    }
    sw_key(ui, list->key) {
        sw_div(ui, sw_s.overflow_y_auto, sw_s.flex_1, sw_s.gap(0),
               sw_s.cache(1)) {
            for (int i = 0; i < list->count; i++) {
                sw_key(ui, i) {
                    if (sw_btn(ui, "item", sw_s.h(6)))
                        list->clicked = i;
                }
            }
        }
    }
    sw_div(ui, sw_s.h(2)) {
    }
}

static void test_scroll(void) {
    struct list_state list = { .count = 8, .clicked = -1 };
    sw_app app = {
        .draw = list_draw,
        .state = &list,
        .width = 120,
        .height = 112,
    };
    sw_ui ui;
    CHECK(ui_init(&ui, &app));
    ui_set_scale(&ui, 180);
    enum { W = 180, H = 168 };
    uint32_t pixels[W * H], reference[W * H];
    struct frame_cache cache = { 0 };
    ui_render_cached(&ui, pixels, W, H, &cache);
    /* Visible rows are clipped to [24,88), even at fractional scale. */
    CHECK(ui_widget_at(&ui, 16, 87) == ui.last_hits[2].id);
    CHECK(!ui_widget_at(&ui, 16, 88));
    CHECK(!ui_widget_at(&ui, 104, 40));
    ui.pointer_inside = true;
    ui.pointer_x = 16;
    ui.pointer_y = 12;
    CHECK(!sw__scroll(&ui, 12));
    ui.pointer_y = 40;
    ui.pressed = ui_widget_at(&ui, 16, 40);
    CHECK(sw__scroll(&ui, 12.5f));
    CHECK(!ui.pressed);
    CHECK(sw__scroll(&ui, 0.5f));
    /* As the window does, so the hover is right after the scroll. */
    ui_render_settled(&ui, pixels, W, H, &cache);
    CHECK(cache.damage_count == 1 && cache.damage[0].h == 96);
    ui_render_cached(&ui, pixels, W, H, &cache);
    CHECK(cache.damage_count == 0);
    CHECK(NEAR(ui.last_hits[0].y, 11));
    CHECK(!ui_widget_at(&ui, 16, 23));
    CHECK(ui_widget_at(&ui, 16, 24) == ui.last_hits[0].id);
    ui_render(&ui, reference, W, H);
    CHECK(!memcmp(reference, pixels, sizeof pixels));
    CHECK(pixels[32 * W + 24] == ui.theme->colors[sw_c.base_100]);
    CHECK(pixels[133 * W + 24] == ui.theme->colors[sw_c.base_100]);
    ui.released = ui_widget_at(&ui, 16, 40);
    ui_render(&ui, pixels, W, H);
    CHECK(list.clicked == 1);

    /* Grab the thumb, drag beyond the bottom, then page up. */
    ui.pointer_x = 106;
    ui.pointer_y = 32;
    CHECK(sw__scroll_press(&ui) && ui.drag_view);
    ui.pointer_y = 120;
    CHECK(sw__scroll_drag(&ui));
    ui.drag_view = 0;
    ui_render(&ui, pixels, W, H);
    CHECK(NEAR(ui.last_hits[7].y + ui.last_hits[7].h, 88));
    ui.pointer_y = 80;
    CHECK(!sw__scroll(&ui, 10));
    ui.pointer_y = 28;
    CHECK(sw__scroll_press(&ui) && !ui.drag_view);
    ui_render(&ui, pixels, W, H);
    CHECK(NEAR(ui.last_hits[0].y, 24 - 64));

    ui.pointer_y = 46;
    CHECK(sw__scroll_press(&ui) && ui.drag_view);
    list.key++;
    ui_render(&ui, pixels, W, H);
    CHECK(NEAR(ui.last_hits[0].y, 24));
    CHECK(!ui.drag_view);
    CHECK(sw__scroll(&ui, 300));
    list.count = 1;
    ui_render(&ui, pixels, W, H);
    CHECK(NEAR(ui.last_hits[0].y, 24));
    CHECK(ui_widget_at(&ui, 106, 28) == ui.last_hits[0].id);
    CHECK(!sw__scroll(&ui, 10) && !sw__scroll_press(&ui));
    list.count = 0;
    ui_render(&ui, pixels, W, H);
    CHECK(!ui.last_hit_count && !sw__scroll(&ui, -1));
    free(cache.nodes);
    ui_free(&ui);
}

static void nested_draw(sw_ui *ui, void *data) {
    char (*fields)[8] = data;
    sw_div(ui, sw_s.overflow_y_auto, sw_s.h(20)) {
        sw_div(ui, sw_s.overflow_y_auto, sw_s.h(12)) {
            for (int i = 0; i < 3; i++)
                sw_input(ui, fields[i], 8);
        }
        sw_space(ui, 10, 64);
    }
}

static void test_nested_scroll(void) {
    char fields[3][8] = { "a", "b", "c" };
    sw_app app = {
        .draw = nested_draw,
        .state = fields,
        .width = 144,
        .height = 96,
    };
    sw_ui ui;
    CHECK(ui_init(&ui, &app));
    uint32_t pixels[144 * 96];
    ui_render(&ui, pixels, 144, 96);
    ui.pointer_inside = true;
    ui.pointer_x = ui.pointer_y = 16;
    CHECK(sw__scroll(&ui, 200));
    ui_render(&ui, pixels, 144, 96);
    CHECK(NEAR(ui.last_hits[2].y, 24));
    CHECK(NEAR(ui.layout[2].y, 8));
    CHECK(sw__scroll(&ui, 16));
    ui_render(&ui, pixels, 144, 96);
    CHECK(NEAR(ui.layout[2].y, -8));
    CHECK(!ui_widget_at(&ui, 16, 7));
    ui_tab(&ui, false);
    ui_render(&ui, pixels, 144, 96);
    CHECK(ui.focus == ui.last_hits[0].id);
    CHECK(NEAR(ui.last_hits[0].y, 8));
    ui_tab(&ui, true);
    ui_render(&ui, pixels, 144, 96);
    CHECK(ui.focus == ui.last_hits[2].id);
    CHECK(NEAR(ui.last_hits[2].y, 24));
    ui_free(&ui);
}

struct current_state {
    int current;
    bool labels;
};

static void current_draw(sw_ui *ui, void *data) {
    struct current_state *s = data;
    sw_div(ui, sw_s.overflow_y_auto, sw_s.h(20), sw_s.gap(0)) {
        for (int i = 0; i < 10; i++) {
            sw_style on = sw_s.scroll_into_view(i == s->current);
            if (s->labels)
                sw_label(ui, "item", sw_s.h(5), on);
            else
                sw_btn(ui, "item", sw_s.h(5), on);
        }
    }
}

/* Rows are 20 px in an 80 px list, whose top is at 8. */
static void check_scroll_into_view(bool labels) {
    struct current_state s = { .current = 6, .labels = labels };
    sw_app app = {
        .draw = current_draw,
        .state = &s,
        .width = 144,
        .height = 96,
    };
    sw_ui ui;
    CHECK(ui_init(&ui, &app));
    uint32_t pixels[144 * 96];
    ui.pointer_inside = true;
    ui.pointer_x = ui.pointer_y = 16;

    /* The first frame opens at the current item, just far enough down. */
    ui_render(&ui, pixels, 144, 96);
    CHECK(NEAR(ui.layout[2].y, 8 - 60));
    /* The user can scroll away, and it stays there. */
    CHECK(sw__scroll(&ui, -60));
    ui_render(&ui, pixels, 144, 96);
    CHECK(NEAR(ui.layout[2].y, 8));
    /* A visible item doesn't move the list; one below or above does. */
    s.current = 1;
    ui_render(&ui, pixels, 144, 96);
    CHECK(NEAR(ui.layout[2].y, 8));
    s.current = 9;
    ui_render(&ui, pixels, 144, 96);
    CHECK(NEAR(ui.layout[2].y, 8 - 120));
    s.current = 2;
    ui_render(&ui, pixels, 144, 96);
    CHECK(NEAR(ui.layout[2].y, 8 - 40));
    /* None, then the same one again, counts as a change. */
    s.current = -1;
    CHECK(sw__scroll(&ui, 80));
    ui_render(&ui, pixels, 144, 96);
    CHECK(NEAR(ui.layout[2].y, 8 - 120));
    s.current = 2;
    ui_render(&ui, pixels, 144, 96);
    CHECK(NEAR(ui.layout[2].y, 8 - 40));
    ui_free(&ui);
}

static void outside_draw(sw_ui *ui, void *data) {
    (void)data;
    sw_label(ui, "nothing scrolls here", sw_s.scroll_into_view(true));
}

static void test_scroll_into_view(void) {
    check_scroll_into_view(false);
    check_scroll_into_view(true);

    sw_app app = { .draw = outside_draw, .width = 40, .height = 30 };
    sw_ui ui;
    uint32_t pixels[40 * 30];
    CHECK(ui_init(&ui, &app));
    ui_render(&ui, pixels, 40, 30);
    ui_free(&ui);
}

struct pointer_state {
    sw_pointer space, row, label, btn, dial;
    int draws, volume, changes, inner;
    bool disabled;
};

/* A 40 x 20 space, a row with a button in it, and a range, from 8, 8. */
static void pointer_draw(sw_ui *ui, void *data) {
    struct pointer_state *s = data;
    s->draws++;
    sw_space(ui, 40, 20, sw_s.pointer(&s->space));
    sw_div(ui, sw_s.pointer(&s->row), sw_s.flex_row, sw_s.h(5)) {
        if (sw_btn(ui, "in", sw_s.w(10)))
            s->inner++;
    }
    if (sw_range(ui, &s->volume, sw_s.w_px(120), sw_s.disabled(s->disabled)))
        s->changes++;
}

/* Draw as the window does: again while a frame asks for it. */
static int settle(sw_ui *ui, uint32_t *pixels) {
    int frames = 0;
    do {
        ui_render(ui, pixels, 144, 112);
    } while (++frames < 10 && ui->acted);
    return frames;
}

static bool move_to(sw_ui *ui, int x, int y) {
    ui->pointer_inside = true;
    return ui_move(ui, (float)x, (float)y);
}

static void press(sw_ui *ui) {
    ui_press(ui, ui_widget_at(ui, ui->pointer_x, ui->pointer_y));
}

static uint32_t clock_ms; /* clicks a second apart, unless a test says */

static void let_go(sw_ui *ui) {
    ui_release(ui, ui_widget_at(ui, ui->pointer_x, ui->pointer_y),
               clock_ms += 1000);
}

static void test_pointer(void) {
    struct pointer_state s = { .volume = 30 };
    sw_app app = {
        .draw = pointer_draw,
        .state = &s,
        .width = 144,
        .height = 112,
    };
    sw_ui ui;
    uint32_t pixels[144 * 112];
    CHECK(ui_init(&ui, &app));
    /* The button stretches, which it learns after the first. */
    CHECK(settle(&ui, pixels) == 2);
    CHECK(!s.space.over && s.space.w == 40 && s.volume == 30);

    /* Hover is reported once, and then the frames stop. */
    move_to(&ui, 18, 13);
    CHECK(settle(&ui, pixels) == 2);
    CHECK(s.space.over && !s.space.down && !s.space.clicked);
    CHECK(s.space.x == 10 && s.space.y == 5);
    CHECK(s.space.w == 40 && s.space.h == 20);
    CHECK(settle(&ui, pixels) == 1);
    CHECK(!move_to(&ui, 18, 13) && move_to(&ui, 19, 13));
    CHECK(settle(&ui, pixels) == 2 && s.space.x == 11);
    move_to(&ui, 18, 13);

    /* Held down, it follows the pointer past its edges. */
    press(&ui);
    CHECK(ui.pressed != UI_NO_WIDGET);
    CHECK(settle(&ui, pixels) == 2 && s.space.down);
    move_to(&ui, 2, 100);
    CHECK(settle(&ui, pixels) == 2);
    CHECK(s.space.down && !s.space.over && s.space.x == -6 && s.space.dragged);
    CHECK(!s.row.over && !s.row.down);

    /* Let go outside: one last down where it ended, and no click. */
    move_to(&ui, 100, 13);
    let_go(&ui);
    ui_render(&ui, pixels, 144, 112);
    CHECK(s.space.down && !s.space.clicked && s.space.x == 92);
    CHECK(ui.acted);
    CHECK(settle(&ui, pixels) == 1 && !s.space.down);

    /* Down and up between two frames is still one down and one click. */
    move_to(&ui, 18, 13);
    settle(&ui, pixels);
    press(&ui);
    let_go(&ui);
    ui_render(&ui, pixels, 144, 112);
    CHECK(s.space.down && s.space.clicked && ui.acted);
    CHECK(settle(&ui, pixels) == 1);
    CHECK(!s.space.down && !s.space.clicked);

    /* A button in a div takes its own clicks; the rest are the div's. */
    move_to(&ui, 12, 44);
    settle(&ui, pixels);
    CHECK(s.row.over); /* as :hover in CSS */
    press(&ui);
    let_go(&ui);
    ui_render(&ui, pixels, 144, 112);
    CHECK(s.inner == 1 && !s.row.clicked);
    move_to(&ui, 100, 44);
    settle(&ui, pixels);
    CHECK(s.row.over);
    press(&ui);
    let_go(&ui);
    ui_render(&ui, pixels, 144, 112);
    CHECK(s.inner == 1 && s.row.clicked);

    /* The range: thumb 20 px, so 100 px of travel from 8 + 10. */
    move_to(&ui, 18 + 75, 70);
    settle(&ui, pixels);
    CHECK(s.volume == 30);
    press(&ui);
    CHECK(ui.pressed);
    settle(&ui, pixels);
    CHECK(s.volume == 75 && s.changes == 1);
    settle(&ui, pixels);
    CHECK(s.changes == 1);
    let_go(&ui);
    settle(&ui, pixels);
    /* Caught 6 px off the thumb's centre, it moves with the pointer. */
    press(&ui);
    move_to(&ui, 99, 70);
    settle(&ui, pixels);
    CHECK(s.volume == 75 && s.changes == 1);
    move_to(&ui, 89, 70);
    settle(&ui, pixels);
    CHECK(s.volume == 65 && s.changes == 2);
    move_to(&ui, 5000, 0);
    settle(&ui, pixels);
    CHECK(s.volume == 100 && s.changes == 3);
    move_to(&ui, -5000, 0);
    let_go(&ui);
    settle(&ui, pixels);
    CHECK(s.volume == 0 && s.changes == 4);
    s.disabled = true;
    settle(&ui, pixels);
    CHECK(!ui_widget_at(&ui, 93, 70));
    ui_free(&ui);
}

/* An absolute child is placed in its parent's box and takes no room there. */
static void test_absolute(void) {
    for (int dir = LAYOUT_COL; dir <= LAYOUT_ROW; dir++) {
        struct layout_node n[8];
        int count = 0;
        int root = add_box(n, &count, -1, LAYOUT_COL);
        int box = add_box(n, &count, root, (unsigned char)dir);
        for (int side = 0; side < 4; side++)
            n[box].pad[side] = 10;
        n[box].gap = 8;
        int first = add(n, &count, box, 50, 20);
        int cover = add_box(n, &count, box, LAYOUT_COL);
        int inner = add(n, &count, cover, 30, 10);
        int last = add(n, &count, box, 60, 30);
        int corner = add(n, &count, box, 16, 12);
        int loose = add(n, &count, box, 500, 4);
        layout_detach(n, cover);
        layout_detach(n, corner);
        layout_detach(n, loose);
        layout_detach(n, loose); /* twice is once */
        n[cover].pin = 15;
        n[cover].pad[LAYOUT_LEFT] = 5;
        n[corner].pin = 1 << LAYOUT_RIGHT | 1 << LAYOUT_BOTTOM;
        n[corner].inset[LAYOUT_RIGHT] = 3;
        n[corner].inset[LAYOUT_BOTTOM] = -4;
        n[loose].shrinks = true;
        n[loose].min_w = 40;
        lay_out(n, count, 200, 300);

        float w = 200, h = dir == LAYOUT_ROW ? 50 : 78;
        CHECK(n[box].last_child == last);
        CHECK(NEAR(n[box].width, w) || dir == LAYOUT_COL ||
              NEAR(n[box].width, 138));
        w = n[box].width;
        CHECK(NEAR(n[box].height, h));
        CHECK(dir == LAYOUT_ROW ? NEAR(n[last].x, 68) : NEAR(n[last].y, 38));
        CHECK(NEAR(n[first].x, 10) && NEAR(n[first].y, 10));
        CHECK(NEAR(n[cover].x, 0) && NEAR(n[cover].y, 0));
        CHECK(NEAR(n[cover].width, w) && NEAR(n[cover].height, h));
        CHECK(NEAR(n[inner].x, 5) && NEAR(n[inner].y, 0));
        CHECK(NEAR(n[corner].x, w - 3 - 16));
        CHECK(NEAR(n[corner].y, h + 4 - 12));
        CHECK(NEAR(n[corner].width, 16) && NEAR(n[corner].height, 12));
        /* What can wrap keeps to the room between the paddings. */
        CHECK(NEAR(n[loose].x, 10) && NEAR(n[loose].width, w - 20));

        /* Unpinned, it goes where an only child would. */
        n[box].justify = LAYOUT_END;
        n[box].items = LAYOUT_CENTER;
        n[corner].pin = 0;
        lay_out(n, count, 200, 300);
        w = n[box].width;
        if (dir == LAYOUT_ROW) {
            CHECK(NEAR(n[corner].x, w - 10 - 16));
            CHECK(NEAR(n[corner].y, (h - 12) / 2));
        } else {
            CHECK(NEAR(n[corner].x, (w - 16) / 2));
            CHECK(NEAR(n[corner].y, h - 10 - 12));
        }
    }

    /* It scrolls along, and doesn't make its parent scroll. */
    struct layout_node n[4];
    struct layout_scroll scroll = { .offset = 7 };
    int count = 0;
    int view = add_box(n, &count, -1, LAYOUT_COL);
    n[view].scroll = &scroll;
    add(n, &count, view, 50, 120);
    int mark = add(n, &count, view, 10, 900);
    layout_detach(n, mark);
    n[mark].pin = 1 << LAYOUT_TOP | 1 << LAYOUT_RIGHT;
    lay_out(n, count, 100, 80);
    CHECK(NEAR(scroll.max, 40) && NEAR(scroll.offset, 7));
    CHECK(NEAR(n[mark].y, -7));
    CHECK(NEAR(n[mark].x, 100 - SCROLL_GUTTER - 10));
}

struct layers_state {
    sw_pointer scene, card;
    int clicks;
    float opacity;
    uint32_t scene_color;
    bool scrolls, spill;
    int at;
};

/* A scene of 128 by 96 from (8, 8), with a layer of widgets over it. */
static void layers_draw(sw_ui *ui, void *data) {
    struct layers_state *s = data;
    sw_div(ui, sw_s.flex_1, sw_s.gap(0)) {
        if (s->scrolls) {
            sw_div(ui, sw_s.flex_1, sw_s.overflow_y_auto)
                for (int i = 0; i < 9; i++)
                    sw_label(ui, "Under");
        } else {
            sw_rect r = sw_space(ui, 0, 0, sw_s.w_full, sw_s.flex_1,
                                 sw_s.pointer(&s->scene));
            sw_fill_argb(ui, r, 0, s->scene_color);
        }
        if (s->spill) {
            sw_space(ui, 0, 0);
            sw_fill(ui, (sw_rect){ s->at, -20, 9, 9 }, 0, sw_c.error);
        }
        sw_div(ui, sw_s.absolute, sw_s.inset(0), sw_s.p(2)) {
            /* A clickable card with a panel inside. */
            sw_div(ui, sw_s.pointer(&s->card), sw_s.flex_row, sw_s.h_px(40),
                   sw_s.w_px(100), sw_s.cache(0)) {
                sw_div(ui, sw_s.w_px(40), sw_s.rounded.lg, sw_s.bg.base_300,
                       sw_s.bg_opacity(s->opacity)) {
                }
                if (sw_btn(ui, "Go", sw_s.sm))
                    s->clicks++;
            }
            sw_div(ui, sw_s.absolute, sw_s.left(2), sw_s.bottom(2),
                   sw_s.w_px(40), sw_s.h_px(20), sw_s.bg.primary,
                   sw_s.bg_opacity(50)) {
            }
        }
    }
}

/* Click at a place, and say who got it: s, c or -. */
static char who(sw_ui *ui, struct layers_state *s, uint32_t *pixels, int x,
                int y) {
    move_to(ui, x, y);
    settle(ui, pixels);
    press(ui);
    let_go(ui);
    ui_render(ui, pixels, 144, 112);
    char got = s->scene.clicked ? 's' : s->card.clicked ? 'c' : '-';
    settle(ui, pixels);
    return got;
}

static void test_layers(void) {
    struct layers_state s = { .opacity = 50, .scene_color = 0xff204060 };
    sw_app app = {
        .draw = layers_draw,
        .state = &s,
        .width = 144,
        .height = 112,
    };
    sw_ui ui;
    uint32_t pixels[144 * 112], reference[144 * 112];
    CHECK(ui_init(&ui, &app));
    settle(&ui, pixels);

    /* The layer lets the scene have the mouse, but a panel doesn't. */
    CHECK(who(&ui, &s, pixels, 120, 80) == 's');
    CHECK(who(&ui, &s, pixels, 30, 90) == '-');
    CHECK(!s.scene.over);
    /* One inside a card leaves the click to the card, not the scene. */
    CHECK(who(&ui, &s, pixels, 30, 30) == 'c');
    CHECK(s.card.over && !s.scene.over);
    CHECK(who(&ui, &s, pixels, 80, 30) == '-' && s.clicks == 1);
    /* Without its background it isn't there, but the card still is. */
    s.opacity = 0;
    CHECK(who(&ui, &s, pixels, 30, 30) == 'c');
    s.opacity = 50;

    /* Half of each colour, and the scene shows beside it. */
    settle(&ui, pixels);
    uint32_t panel = ui.theme->colors[SW_PRIMARY], got = pixels[90 * 144 + 30];
    for (int shift = 0; shift < 24; shift += 8) {
        int half =
            (int)((panel >> shift & 255) + (s.scene_color >> shift & 255)) / 2;
        CHECK(abs((int)(got >> shift & 255) - half) <= 2);
    }
    CHECK(got >> 24 == 255 && pixels[90 * 144 + 100] == s.scene_color);

    /* What changes under a cached panel shows through it, also a drawing
     * that leaves its space and moves. */
    struct frame_cache c = { 0 };
    ui_render_cached(&ui, pixels, 144, 112, &c);
    s.spill = true;
    ui_render_cached(&ui, pixels, 144, 112, &c);
    for (int i = 0; i < 12; i++) {
        s.scene_color += 0x050301;
        s.at = i < 9 ? 10 * i : 200;
        ui_render_cached(&ui, pixels, 144, 112, &c);
        ui_render(&ui, reference, 144, 112);
        CHECK(!memcmp(reference, pixels, sizeof pixels));
    }
    free(c.nodes);

    /* A panel keeps the wheel from a list below it; a plain layer not. */
    s = (struct layers_state){ .opacity = 50, .scrolls = true };
    settle(&ui, pixels);
    move_to(&ui, 30, 90);
    CHECK(!sw__scroll(&ui, 10));
    move_to(&ui, 90, 90);
    CHECK(sw__scroll(&ui, 10));
    ui_free(&ui);
}

struct limits_state {
    sw_rect space, plain;
};

static void limits_draw(sw_ui *ui, void *data) {
    struct limits_state *s = data;
    sw_label(ui, "one two three four", sw_s.max_w_px(72)); /* 1 */
    sw_label(ui, "one two three four", sw_s.max_w_px(72),
             sw_s.truncate);    /* 2 */
    sw_div(ui, sw_s.flex_row) { /* 3 */
        sw_label(ui, "9%", sw_s.min_w(10), sw_s.text.right);
        sw_label(ui, "after");
    }
    s->space = sw_space(ui, 200, 10, sw_s.w_full, sw_s.max_w_px(90));
    s->plain = sw_space(ui, 200, 10, sw_s.max_w_px(70));
}

static void test_limits(void) {
    struct limits_state s;
    sw_app app = { .draw = limits_draw, .state = &s };
    sw_ui ui;
    static uint32_t pixels[300 * 200];

    CHECK(ui_init(&ui, &app));
    ui.width = 300;
    ui.height = 200;
    ui_render(&ui, pixels, 300, 200);
    CHECK(s.plain.w == 70 && !ui.acted); /* known without another frame */
    const struct layout_node *l = ui.layout;
    CHECK(NEAR(l[1].width, 72) && NEAR(l[2].width, 72));
    /* Its height is for the lines it takes at that width. */
    CHECK(NEAR(l[1].height, 3 * l[2].height));
    CHECK(NEAR(l[4].width, 40) && NEAR(l[5].x, 8 + 40 + 8));
    CHECK(s.space.w == 90);
    ui_free(&ui);
}

struct hover_state {
    sw_pointer card;
    uint32_t text, surface;
    int inner;
    bool cached;
};

/* Two rows in a card that takes clicks, from (8, 8), 40 px each. */
static void hover_draw(sw_ui *ui, void *data) {
    struct hover_state *s = data;
    sw_div(ui, sw_s.gap(0), sw_s.pointer(&s->card), sw_s.bg.base_200) {
        sw_div(ui, sw_s.hover.bg.primary, sw_s.h_px(40), sw_s.p(1),
               sw_s.flex_row) {
            sw_look look = sw_look_of(ui, SW_STYLE());
            s->text = look.content;
            s->surface = look.surface;
            if (sw_btn(ui, "in", sw_s.sm))
                s->inner++;
        }
        sw_div(ui, sw_s.h_px(40), sw_s.hover.text.error,
               s->cached ? sw_s.cache(1) : SW_STYLE(), sw_s.bg.base_300) {
            sw_label(ui, "two");
        }
    }
    sw_label(ui, "link", sw_s.hover.text.primary, sw_s.text.muted);
}

/* Is any pixel from one row to another this colour, as a letter's stem is? */
static bool shows(const uint32_t *pixels, int from, int to, uint32_t color) {
    for (int i = from * 144; i < to * 144; i++)
        if (pixels[i] == color)
            return true;
    return false;
}

static void test_hover(void) {
    struct hover_state s = { 0 };
    sw_app app = { .draw = hover_draw, .state = &s };
    sw_ui ui;
    static uint32_t pixels[144 * 112], fresh[144 * 112];
    CHECK(ui_init(&ui, &app));
    const uint32_t *colors = ui.theme->colors;
    ui.width = 144;
    ui.height = 112;
    settle(&ui, pixels);
    CHECK(pixels[45 * 144 + 100] == colors[SW_BASE_200]);
    uint64_t none = ui_hover_at(&ui, 100, 2);

    /* Entering shows at once. The window can tell that it has to draw. */
    move_to(&ui, 100, 45);
    CHECK(ui_hover_at(&ui, 100, 45) != none);
    CHECK(ui_hover_at(&ui, 100, 45) != ui_hover_at(&ui, 100, 60));
    ui_render(&ui, pixels, 144, 112);
    CHECK(pixels[45 * 144 + 100] == colors[SW_PRIMARY]);
    CHECK(s.text == colors[SW_PRIMARY_CONTENT]);
    CHECK(s.surface == colors[SW_PRIMARY]);
    settle(&ui, pixels);
    CHECK(settle(&ui, pixels) == 1);

    /* The click is the card's, and holding it keeps the colour. */
    CHECK(s.card.over);
    press(&ui);
    settle(&ui, pixels);
    CHECK(s.card.down && pixels[45 * 144 + 100] == colors[SW_PRIMARY]);
    let_go(&ui);
    ui_render(&ui, pixels, 144, 112);
    CHECK(s.card.clicked);
    settle(&ui, pixels);

    /* On a button in it too, which keeps its own clicks. */
    move_to(&ui, 20, 20);
    settle(&ui, pixels);
    CHECK(pixels[45 * 144 + 100] == colors[SW_PRIMARY]);
    press(&ui);
    settle(&ui, pixels);
    CHECK(pixels[45 * 144 + 100] == colors[SW_PRIMARY]);
    /* Held, it keeps the mouse from the other row. */
    move_to(&ui, 100, 60);
    settle(&ui, pixels);
    CHECK(shows(pixels, 48, 88, colors[SW_BASE_CONTENT]));
    move_to(&ui, 20, 20);
    let_go(&ui);
    settle(&ui, pixels);
    CHECK(s.inner == 1 && !s.card.clicked);

    /* The other row: only its text changes, in whatever inherits it. */
    move_to(&ui, 100, 60);
    settle(&ui, pixels);
    CHECK(pixels[45 * 144 + 100] == colors[SW_BASE_200]);
    CHECK(pixels[60 * 144 + 100] == colors[SW_BASE_300]);
    CHECK(shows(pixels, 48, 88, colors[SW_ERROR]));

    /* Hover wins over a colour that comes later in the list. */
    move_to(&ui, 12, 100);
    settle(&ui, pixels);
    CHECK(shows(pixels, 92, 112, colors[SW_PRIMARY]));
    CHECK(shows(pixels, 48, 88, colors[SW_BASE_CONTENT]));
    ui_leave(&ui);
    settle(&ui, pixels);
    CHECK(shows(pixels, 92, 112, colors[SW_MUTED]));

    /* With damage tracking it repaints right, and not the whole window. */
    s.cached = true;
    struct frame_cache cache = { 0 };
    ui_render_settled(&ui, pixels, 144, 112, &cache);
    ui_render_settled(&ui, pixels, 144, 112, &cache);
    static const int spots[][2] = { { 100, 45 }, { 100, 60 }, { 100, 45 },
                                    { 12, 100 }, { 100, 60 }, { 140, 2 } };
    for (size_t i = 0; i < sizeof spots / sizeof *spots; i++) {
        move_to(&ui, spots[i][0], spots[i][1]);
        ui_render_settled(&ui, pixels, 144, 112, &cache);
        for (int d = 0; d < cache.damage_count; d++)
            CHECK(cache.damage[d].h < 112);
        ui_render(&ui, fresh, 144, 112);
        CHECK(!memcmp(pixels, fresh, sizeof fresh));
    }
    free(cache.nodes);
    ui_free(&ui);
}

static void hole_paint(const sw_canvas *c, const void *data, size_t bytes);

static void round_side_box(sw_ui *ui, sw_style side) {
    sw_div(ui, sw_s.gap(1)) {
        sw_div(ui, sw_s.h_px(24), sw_s.bg.primary, side) {
        }
        sw_div(ui, sw_s.h_px(24), sw_s.bg.primary, side, sw_s.outline) {
        }
    }
}

/* Each side, filled and outlined. Then sizes mixed, a side that is a pill in a
 * box narrower than its height, on a drawing, and on a field. */
static void rounded_draw(sw_ui *ui, void *data) {
    char text[8] = "text";
    sw_drawing tile = { .width = 40, .height = 28, .paint = hole_paint };
    (void)data;
    sw_div(ui, sw_s.grid_cols(4)) {
        round_side_box(ui, sw_s.rounded_l.xl);
        round_side_box(ui, sw_s.rounded_r.xl);
        round_side_box(ui, sw_s.rounded_t.lg);
        round_side_box(ui, sw_s.rounded_b.full);
        round_side_box(ui, SW_STYLE(sw_s.rounded.sm, sw_s.rounded_l.full));
        round_side_box(ui, SW_STYLE(sw_s.rounded.xl, sw_s.rounded_t.none));
    }
    sw_div(ui, sw_s.flex_row) {
        sw_div(ui, sw_s.w_px(13), sw_s.h_px(28), sw_s.bg.accent,
               sw_s.rounded_l.full) {
        }
        sw_custom(ui, &tile, sw_s.rounded_r.xl);
        sw_input(ui, text, sizeof text, sw_s.w_px(90), sw_s.rounded_r.none);
    }
}

struct held_state {
    char text[16];
    bool w, left, field;
};

static void held_draw(sw_ui *ui, void *data) {
    struct held_state *s = data;
    s->w = sw_key_held(ui, "w");
    s->left = sw_key_held(ui, "Left");
    if (s->field)
        sw_input(ui, s->text, sizeof s->text);
}

/* Keys by their codes, as swan.c sends them. */
static void test_held(void) {
    struct held_state s = { 0 };
    sw_app app = {
        .draw = held_draw,
        .state = &s,
        .width = 144,
        .height = 112,
    };
    sw_ui ui;
    uint32_t pixels[144 * 112];
    CHECK(ui_init(&ui, &app));
    CHECK(settle(&ui, pixels) == 1 && ui.wants_keys && ui.wants_held);
    CHECK(!s.w && !s.left);

    /* Two at once, and one more frame for what was drawn before. */
    CHECK(ui_hold(&ui, 25, "w") && ui_hold(&ui, 113, "left"));
    CHECK(settle(&ui, pixels) == 2 && s.w && s.left);
    CHECK(settle(&ui, pixels) == 1 && s.w && s.left);
    CHECK(ui_hold(&ui, 25, NULL) && !ui_hold(&ui, 25, NULL));
    CHECK(settle(&ui, pixels) == 2 && !s.w && s.left);

    /* The same key again is still one key, and an unknown one is none. */
    ui_hold(&ui, 113, "left");
    CHECK(ui.held_count == 1);
    CHECK(!ui_hold(&ui, 200, "XF86AudioMute") && !ui_hold(&ui, 201, ""));
    for (unsigned code = 1; code < 20; code++)
        ui_hold(&ui, code, "x");
    CHECK(ui.held_count == 8);

    /* Leaving the window lets go of them all. */
    CHECK(ui_hold(&ui, 0, NULL) && !ui_hold(&ui, 0, NULL));
    settle(&ui, pixels);
    CHECK(!s.w && !s.left);

    /* In a text field, W is text. */
    s.field = true;
    ui_hold(&ui, 25, "W");
    settle(&ui, pixels);
    CHECK(s.w);
    ui_tab(&ui, false);
    settle(&ui, pixels);
    CHECK(ui.focus && !s.w);
    ui_free(&ui);
}

struct hole_state {
    int inside; /* what is around the drawing */
    char label[8];
    float line; /* of the path before it */
};

static void hole_paint(const sw_canvas *c, const void *data, size_t bytes) {
    (void)data;
    (void)bytes;
    sw_canvas_fill(c, (sw_rect){ 0, 0, c->width, c->height }, 0xff123456);
}

static void hole_drawing(sw_ui *ui) {
    sw_custom(ui, &(sw_drawing){ .paint = hole_paint }, sw_s.w_px(40),
              sw_s.h_px(20));
    sw__default_size(ui, 300, 150);
    sw__surface_node(ui);
}

static void hole_draw(sw_ui *ui, void *data) {
    struct hole_state *s = data;
    sw_label(ui, s->label, sw_s.h_px(20));
    if (s->inside == 0)
        hole_drawing(ui);
    else if (s->inside == 1)
        sw_div(ui, sw_s.bg.primary, sw_s.p_px(8), sw_s.rounded.lg)
            hole_drawing(ui);
    else if (s->inside == 2) /* its corners are cut off */
        sw_div(ui, sw_s.bg.primary, sw_s.p_px(0), sw_s.w_px(40),
               sw_s.rounded.lg)
            hole_drawing(ui);
    else if (s->inside == 5)
        sw_div(ui, sw_s.bg.primary, sw_s.p_px(0), sw_s.w_px(40),
               sw_s.rounded.lg) {
            sw_custom(ui, &(sw_drawing){ .paint = hole_paint }, sw_s.h_px(20),
                      sw_s.rounded.lg);
            sw__surface_node(ui);
        }
    else if (s->inside == 6) {
        sw_space(ui, 40, 20);
        sw_path(ui, (sw_rect){ 0, 0, 20, 20 }, "M4 4H20", 24, s->line,
                sw_c.error);
        hole_drawing(ui);
    } else if (s->inside == 3)
        sw_div(ui, sw_s.outline, sw_s.p_px(8))
            hole_drawing(ui);
    else
        sw_div(ui, sw_s.h_px(12), sw_s.overflow_y_auto)
            hole_drawing(ui);
}

static struct surface_place holes[4];
static int hole_count;

static bool hole_place(sw_ui *ui, const struct surface_place *at,
                       const void *data, size_t bytes) {
    (void)ui;
    (void)data;
    (void)bytes;
    holes[hole_count++] = *at;
    return at->crop.w > 0;
}

static void hole_update(sw_ui *ui, bool closing) {
    hole_count = 0;
    if (!closing)
        sw__place_surfaces(ui, hole_place);
}

/* The window leaves holes for child surfaces, where they can show. */
static void test_holes(void) {
    struct hole_state s = { .label = "one" };
    sw_app app = {
        .draw = hole_draw,
        .state = &s,
        .width = 144,
        .height = 112,
    };
    sw_ui ui;
    static uint32_t pixels[144 * 112], fresh[144 * 112];
    CHECK(ui_init(&ui, &app));
    settle(&ui, pixels);
    CHECK(pixels[40 * 144 + 10] == 0xff123456); /* painted, with no host */

    ui.update_surfaces = hole_update;
    settle(&ui, pixels);
    const struct surface_place *h = &holes[0];
    CHECK(hole_count == 1 && h->box.x == 8 && h->box.y == 36);
    CHECK(h->width == 40 && h->height == 20);
    CHECK(h->background == ui.theme->colors[SW_BASE_100]);
    CHECK(!pixels[36 * 144 + 8] && !pixels[55 * 144 + 47]);
    CHECK(pixels[35 * 144 + 8] && pixels[56 * 144 + 47]);

    /* A change elsewhere repaints that, and leaves the hole. */
    struct frame_cache cache = { 0 };
    ui_render_cached(&ui, pixels, 144, 112, &cache);
    ui_render_cached(&ui, pixels, 144, 112, &cache);
    snprintf(s.label, sizeof s.label, "two");
    ui_render_cached(&ui, pixels, 144, 112, &cache);
    CHECK(cache.damage_count == 1);
    CHECK(cache.damage[0].y + cache.damage[0].h <= 36);
    ui_render(&ui, fresh, 144, 112);
    CHECK(!memcmp(pixels, fresh, sizeof pixels));

    /* If the canvas takes over, it paints where the hole was. */
    ui.update_surfaces = NULL;
    ui_render_cached(&ui, pixels, 144, 112, &cache);
    CHECK(pixels[40 * 144 + 10] == 0xff123456);
    ui.update_surfaces = hole_update;
    ui_render_cached(&ui, pixels, 144, 112, &cache);
    CHECK(!pixels[40 * 144 + 10]);
    free(cache.nodes);

    /* Over a path whose line reaches it, however wide that is, it can't. */
    s.inside = 6;
    const float lines[] = { 2, 200, 1.2e9f, 3e9f, 3e38f };
    for (int i = 0; i < 5; i++) {
        s.line = lines[i];
        settle(&ui, pixels);
        CHECK(hole_count == 1 && h->crop.w == (i ? 0 : 40));
    }

    /* On another plain colour, whole or inside an outline. */
    s.inside = 1;
    settle(&ui, pixels);
    CHECK(h->crop.w == 40 && h->background == ui.theme->colors[SW_PRIMARY]);
    s.inside = 3;
    settle(&ui, pixels);
    CHECK(h->crop.w == 40 && h->background == ui.theme->colors[SW_BASE_100]);

    /* Not where a rounded corner cuts it: the canvas paints that. */
    s.inside = 2;
    settle(&ui, pixels);
    CHECK(hole_count == 1 && !h->crop.w);
    CHECK(pixels[46 * 144 + 20] == 0xff123456);

    /* A scroll view shows part of it. */
    s.inside = 4;
    settle(&ui, pixels);
    CHECK(h->height == 20 && h->crop.h == 12 && h->box.h == 20);
    CHECK(!pixels[37 * 144 + 10] && pixels[50 * 144 + 10]);
    ui_free(&ui);
    CHECK(!hole_count); /* and closing says so */
}

/* A label and a button in a div, and a dial in a list that scrolls. */
/* Transparent windows. */

struct clear_state {
    bool menu, bridge, wide;
    char time[8];
};

static void clear_draw(sw_ui *ui, void *data) {
    struct clear_state *s = data;
    sw_pointer p;
    sw_div(ui, sw_s.gap(0), sw_s.w_px(90), sw_s.p_px(7), sw_s.bg.base_200,
           sw_s.rounded.full)
        sw_label(ui, s->time, sw_s.text.center);
    if (s->bridge)
        sw_div(ui, sw_s.h_px(8), sw_s.w_px(60), sw_s.pointer(&p)) {
        }
    if (s->menu)
        sw_div(ui, sw_s.bg.base_300, sw_s.rounded.xl, sw_s.p_px(9),
               sw_s.w_px(151)) {
            sw_btn(ui, "One", sw_s.primary);
            sw_btn(ui, "Two");
        }
    sw_div(ui, sw_s.flex_row, sw_s.items.center) {
        sw_btn(ui, "Out", sw_s.rounded.full, sw_s.error);
        sw_badge(ui, "7");
        sw_label(ui, "just text");
    }
    sw_div(ui, sw_s.absolute, sw_s.left_px(170), sw_s.top_px(11), sw_s.w_px(33),
           sw_s.h_px(33), sw_s.bg.accent, sw_s.rounded_l.px(16),
           sw_s.rounded_b.px(5)) {
    }
    sw_space(ui, 40, 20);
    sw_clip(ui, (sw_rect){ 3, 0, 25, 17 }, 6)
        sw_fill(ui, (sw_rect){ 0, 0, 40, 20 }, 3, sw_c.info);
    sw_div(ui, sw_s.absolute, sw_s.left_px(170), sw_s.top_px(60), sw_s.w_px(50),
           sw_s.h_px(30), sw_s.gap(0), sw_s.overflow_y_auto) {
        sw_space(ui, 20, 100, sw_s.bg.success, sw_s.rounded.xl);
    }
}

static bool in_shape(const sw_ui *ui, int x, int y) {
    for (int i = 0; i < ui->shape_count; i++) {
        struct rect r = ui->shape[i];
        if (x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h)
            return true;
    }
    return false;
}

/* The pixels say what is there. A logical pixel is in the shape if the buffer
 * pixel at its middle is at least half covered. */
static void check_shape(unsigned scale) {
    enum { W = 233, H = 251 };
    static uint32_t pixels[2 * W * 2 * H];
    struct clear_state s = { .menu = true, .time = "12:30" };
    sw_app app = {
        .draw = clear_draw,
        .state = &s,
        .style = sw_s.bg.transparent,
    };
    int w = scale_length(W, scale), h = scale_length(H, scale);
    sw_ui ui;
    CHECK(ui_init(&ui, &app));
    ui.width = W;
    ui.height = H;
    ui_set_scale(&ui, scale);
    ui_render_settled(&ui, pixels, w, h, NULL);
    CHECK(ui_shape(&ui) && ui.shaped && !ui_shape(&ui));
    int wrong = 0, on = 0, texts = 0;
    for (int y = 0; y < H; y++) {
        for (int x = 0; x < W; x++) {
            int px = (2 * x + 1) * (int)scale / 240;
            int py = (2 * y + 1) * (int)scale / 240;
            bool drawn = pixels[py * w + px] >> 24 >= 128;
            bool in = in_shape(&ui, x, y);
            /* All of a div that scrolls counts, and text alone
             * doesn't: it is right of the badge. */
            bool view = x >= 170 && x < 220 && y >= 60 && y < 90;
            on += in;
            if (view)
                wrong += !in;
            else if (drawn && !in && x > 104 && y > 130)
                texts++;
            else
                wrong += in != drawn;
        }
    }
    if (wrong)
        fprintf(stderr, "%d wrong at scale %u/120\n", wrong, scale);
    CHECK(!wrong && on > 9000 && texts > 20 && texts < 400);
    CHECK(!in_shape(&ui, 0, 0) && !in_shape(&ui, 8, 8));
    CHECK(in_shape(&ui, 8 + 45, 8) && !in_shape(&ui, 8 + 45, 7));

    /* The gap to the menu, while there is a bridge. */
    int gap = 8 + (int)ui.layout[1].height + 4;
    CHECK(!in_shape(&ui, 20, gap));
    int rects = ui.shape_count;
    s.bridge = true;
    ui_render_settled(&ui, pixels, w, h, NULL);
    CHECK(ui_shape(&ui) && in_shape(&ui, 20, gap + 8));
    CHECK(in_shape(&ui, 8, gap + 8) && !in_shape(&ui, 7, gap + 8));
    CHECK(in_shape(&ui, 67, gap + 8) && !in_shape(&ui, 68, gap + 8));
    s.bridge = s.menu = false;
    ui_render_settled(&ui, pixels, w, h, NULL);
    CHECK(ui_shape(&ui) && !in_shape(&ui, 130, 120));
    CHECK(ui.shape_count < rects);

    /* Under a title bar of swan's own. */
    ui.host.top = 32;
    ui_render_settled(&ui, pixels, w, h, NULL);
    CHECK(ui_shape(&ui) && in_shape(&ui, 0, 0) && in_shape(&ui, W - 1, 31));
    CHECK(!in_shape(&ui, 0, 32) && !in_shape(&ui, 8 + 45, 32 + 7));
    CHECK(in_shape(&ui, 8 + 45, 32 + 8));

    /* The window can get its background back. */
    app.style = sw_s.bg.base_100;
    ui_render_settled(&ui, pixels, w, h, NULL);
    CHECK(ui_shape(&ui) && !ui.shaped && !ui_shape(&ui));
    ui_free(&ui);
}

/* A clock like Waybar's. Its pill has only sw_s.pointer, and is drawn inside
 * by hand. solid gives it a background instead, which mustn't matter. */
struct clock_state {
    bool solid, menu;
};

static void clock_draw(sw_ui *ui, void *data) {
    const struct clock_state *s = data;
    sw_pointer pill, bridge, menu;
    sw_div(ui, sw_s.items.end, sw_s.gap(0)) {
        sw_div(ui, sw_s.pointer(&pill), sw_s.rounded.full, sw_s.p(0),
               s->solid ? sw_s.bg.primary : sw_s.bg.transparent) {
            sw_space(ui, 91, 27);
            sw_clip(ui, (sw_rect){ 0, 9, 91, 18 }, 0)
                sw_fill_argb(ui, (sw_rect){ 0, 0, 91, 27 }, 14, 0xb3ff8000);
            sw_clip(ui, (sw_rect){ 0, 0, 91, 9 }, 0)
                sw_fill_argb(ui, (sw_rect){ 0, 0, 91, 27 }, 14, 0xb3404040);
        }
        if (s->menu) {
            sw_div(ui, sw_s.pointer(&bridge), sw_s.w_px(186), sw_s.h_px(4)) {
            }
            sw_div(ui, sw_s.pointer(&menu), sw_s.bg.base_200,
                   sw_s.bg_opacity(92), sw_s.rounded.xl, sw_s.w_px(186),
                   sw_s.h_px(60)) {
            }
        }
    }
}

static void check_clock(unsigned scale) {
    enum { W = 202, H = 120 };
    static uint32_t pixels[2 * W * 2 * H];
    static bool solid[W * H];
    struct clock_state s = { .solid = true };
    sw_app app = {
        .draw = clock_draw,
        .state = &s,
        .style = sw_s.bg.transparent,
    };
    int w = scale_length(W, scale), h = scale_length(H, scale);
    sw_ui ui;
    CHECK(ui_init(&ui, &app));
    ui.width = W;
    ui.height = H;
    ui_set_scale(&ui, scale);
    ui_render_settled(&ui, pixels, w, h, NULL);
    CHECK(ui_shape(&ui));
    for (int i = 0; i < W * H; i++)
        solid[i] = in_shape(&ui, i % W, i / W);
    s.solid = false;
    ui_render_settled(&ui, pixels, w, h, NULL);
    ui_shape(&ui);
    int differ = 0;
    for (int i = 0; i < W * H; i++)
        differ += solid[i] != in_shape(&ui, i % W, i / W);
    CHECK(!differ);
    /* The pill is at 103,8 and 91 x 27. Its corners aren't in it, nor is
     * the empty side of the div around it. */
    CHECK(in_shape(&ui, 103, 8 + 13) && in_shape(&ui, 193, 8 + 13));
    CHECK(!in_shape(&ui, 102, 8 + 13) && !in_shape(&ui, 194, 8 + 13));
    CHECK(in_shape(&ui, 150, 8) && in_shape(&ui, 150, 34));
    CHECK(!in_shape(&ui, 150, 7) && !in_shape(&ui, 150, 35));
    CHECK(!in_shape(&ui, 104, 9) && !in_shape(&ui, 192, 9));
    CHECK(!in_shape(&ui, 104, 33) && !in_shape(&ui, 192, 33));
    CHECK(!in_shape(&ui, 60, 8 + 13));
    s.menu = true;
    ui_render_settled(&ui, pixels, w, h, NULL);
    CHECK(ui_shape(&ui));
    CHECK(!in_shape(&ui, 60, 34) && !in_shape(&ui, 104, 9));
    CHECK(in_shape(&ui, 8, 35) && in_shape(&ui, 193, 38));
    CHECK(!in_shape(&ui, 7, 36) && !in_shape(&ui, 194, 36));
    CHECK(!in_shape(&ui, 8, 39) && in_shape(&ui, 100, 98));
    CHECK(!in_shape(&ui, 100, 99) && !in_shape(&ui, 8, 98));
    s.menu = false;
    ui_render_settled(&ui, pixels, w, h, NULL);
    CHECK(ui_shape(&ui) && !in_shape(&ui, 100, 36));
    ui_free(&ui);
}

static void blend_draw(sw_ui *ui, void *data) {
    (void)data;
    sw_label(ui, "Text on nothing", sw_s.text.primary, sw_s.font.bold);
    sw_div(ui, sw_s.bg.primary, sw_s.bg_opacity(40), sw_s.rounded.full) {
        sw_label(ui, "On a see-through pill", sw_s.text.error);
        sw_div(ui, sw_s.bg.accent, sw_s.bg_opacity(70), sw_s.rounded.md)
            sw_label(ui, "Twice");
    }
    sw_div(ui, sw_s.flex_row) {
        sw_btn(ui, "A", sw_s.outline);
        sw_btn(ui, "B", sw_s.ghost);
        sw_btn(ui, "C", sw_s.icon(sw_icon_save));
    }
    sw_space(ui, 100, 30);
    sw_line(ui, 3, 3, 80, 25, 2.5f, sw_c.info);
    sw_arc_argb(ui, (sw_rect){ 60, 0, 30, 30 }, 5, 0.1f, 0.8f, 0x90ff8000);
    sw_clip(ui, (sw_rect){ 10, 5, 40, 20 }, 9)
        sw_fill_argb(ui, (sw_rect){ 0, 0, 60, 30 }, 0, 0x5500ff00);
}

/* Put over the usual background, a transparent window is the usual one. */
static void test_clear_blending(void) {
    enum { W = 300, H = 330 };
    static uint32_t clear[W * H], solid[W * H];
    sw_app app = {
        .draw = blend_draw,
        .width = W * 2 / 3,
        .height = H * 2 / 3,
        .theme = "latte",
        .style = sw_s.bg.transparent,
    };
    sw_ui ui;
    CHECK(ui_init(&ui, &app));
    ui_set_scale(&ui, 180);
    memset(clear, 0xaa, sizeof clear);
    ui_render_settled(&ui, clear, W, H, NULL);
    app.style = sw_s.bg.base_100;
    ui_render_settled(&ui, solid, W, H, NULL);
    CHECK(!ui_shape(&ui));
    uint32_t back = ui.theme->colors[SW_BASE_100];
    int none = 0, some = 0, all = 0, bad = 0, most = 0;
    for (int i = 0; i < W * H; i++) {
        int a = (int)(clear[i] >> 24);
        none += a == 0;
        some += a > 0 && a < 255;
        all += a == 255;
        for (int shift = 0; shift < 24; shift += 8) {
            int c = (int)(clear[i] >> shift & 255);
            int b = (int)(back >> shift & 255);
            int want = (int)(solid[i] >> shift & 255);
            int off = abs(c + (b * (255 - a) + 127) / 255 - want);
            bad += c > a; /* it is premultiplied */
            most = off > most ? off : most;
        }
    }
    CHECK(clear[0] == 0 && none > 10000 && some > 5000 && all > 1000);
    CHECK(!bad && most <= 2);
    ui_free(&ui);
}

static void clear_cache_draw(sw_ui *ui, void *data) {
    const struct clear_state *s = data;
    sw_div(ui, sw_s.cache(1), sw_s.bg.primary, sw_s.bg_opacity(40),
           sw_s.rounded.full)
        sw_label(ui, "Kept");
    sw_label(ui, s->time);
    sw_div(ui, sw_s.w_px(s->wide ? 90 : 50), sw_s.bg.accent,
           sw_s.bg_opacity(50), sw_s.rounded.xl)
        sw_label(ui, s->time);
}

/* What was there is cleared before it is painted again. */
static void test_clear_damage(void) {
    enum { W = 180, H = 150 };
    static uint32_t pixels[W * H], fresh[W * H];
    struct clear_state s = { .time = "12:30" };
    sw_app app = {
        .draw = clear_cache_draw,
        .state = &s,
        .width = W,
        .height = H,
        .style = sw_s.bg.transparent,
    };
    struct frame_cache cache = { 0 };
    sw_ui ui;
    CHECK(ui_init(&ui, &app));
    memset(pixels, 0xaa, sizeof pixels);
    bool part = false;
    for (int i = 0; i < 8; i++) {
        if (i > 1)
            snprintf(s.time, sizeof s.time, "12:%d", 30 + i);
        s.wide = i > 5;
        ui_render_cached(&ui, pixels, W, H, &cache);
        part |= cache.damage_count > 0 && cache.damage[0].h < H;
        ui_render(&ui, fresh, W, H);
        CHECK(!memcmp(pixels, fresh, sizeof pixels));
    }
    CHECK(part && pixels[0] == 0);
    /* A change of the window's background repaints it all, both ways. */
    app.style = sw_s.p(2);
    ui_render_cached(&ui, pixels, W, H, &cache);
    CHECK(pixels[0] == ui.theme->colors[SW_BASE_100]);
    app.style = sw_s.bg.transparent;
    ui_render_cached(&ui, pixels, W, H, &cache);
    CHECK(pixels[0] == 0 && !memcmp(pixels, fresh, sizeof pixels));
    free(cache.nodes);
    ui_free(&ui);
}

static void alpha_draw(sw_ui *ui, void *data) {
    (void)data;
    sw_div(ui, sw_s.bg.base_200, sw_s.w_px(40), sw_s.h_px(20)) {
    }
    sw_div(ui, sw_s.bg.base_200, sw_s.bg_opacity(50), sw_s.w_px(40),
           sw_s.h_px(20)) {
    }
}

/* The alpha of a theme's colours counts, along with sw_s.bg_opacity. */
static void test_theme_alpha(void) {
    static uint32_t pixels[60 * 80];
    sw_theme theme = *sw_theme_find("dark");
    theme.colors[SW_BASE_200] = 0xb3ffffff;
    sw_app app = {
        .draw = alpha_draw,
        .custom_theme = &theme,
        .width = 60,
        .height = 80,
        .style = sw_s.bg.transparent,
    };
    sw_ui ui;
    CHECK(ui_init(&ui, &app));
    ui_render_settled(&ui, pixels, 60, 80, NULL);
    CHECK(pixels[10 * 60 + 10] == 0xb3b3b3b3);
    CHECK(pixels[40 * 60 + 10] >> 24 == 0xb3 * 128 / 255);
    /* A window that is only see-through still has all of the mouse. */
    theme.colors[SW_BASE_100] = 0x80000000;
    app.style = sw_s.p(2);
    ui_render_settled(&ui, pixels, 60, 80, NULL);
    CHECK(pixels[0] == 0x80000000 && !ui_shape(&ui) && !ui.shaped);
    ui_free(&ui);
}

/* A shader's surface shows wherever the window is clear, past its corners too,
 * so the canvas paints it there. On a solid panel it is as ever. */
static void test_clear_holes(void) {
    struct hole_state s = { .label = "one" };
    sw_app app = {
        .draw = hole_draw,
        .state = &s,
        .width = 144,
        .height = 112,
        .style = sw_s.bg.transparent,
    };
    static uint32_t pixels[144 * 112];
    sw_ui ui;
    CHECK(ui_init(&ui, &app));
    ui.update_surfaces = hole_update;
    settle(&ui, pixels);
    CHECK(hole_count == 1 && !holes[0].crop.w);
    CHECK(pixels[40 * 144 + 10] == 0xff123456 && !pixels[0]);
    CHECK(ui_shape(&ui));
    CHECK(in_shape(&ui, 8, 36) && in_shape(&ui, 47, 55));
    CHECK(!in_shape(&ui, 7, 36) && !in_shape(&ui, 48, 55));
    CHECK(!in_shape(&ui, 10, 15)); /* the label */
    s.inside = 1;
    settle(&ui, pixels);
    CHECK(holes[0].crop.w == 40 && !pixels[50 * 144 + 20]);
    CHECK(ui_shape(&ui) && in_shape(&ui, 20, 50));
    /* As round as its panel, which hides its corners only if the window
     * does. */
    s.inside = 5;
    settle(&ui, pixels);
    CHECK(!holes[0].crop.w && !pixels[36 * 144 + 8]);
    CHECK(pixels[46 * 144 + 20] == 0xff123456);
    app.style = sw_s.bg.base_100;
    settle(&ui, pixels);
    CHECK(holes[0].crop.w == 40);
    ui_free(&ui);
}

static void test_clear(void) {
    static const unsigned scales[] = { 120, 150, 180, 200, 240 };
    for (int i = 0; i < 5; i++) {
        check_shape(scales[i]);
        check_clock(scales[i]);
    }
    test_clear_blending();
    test_clear_damage();
    test_theme_alpha();
    test_clear_holes();
}

static void clicks_draw(sw_ui *ui, void *data) {
    struct pointer_state *s = data;
    s->draws++;
    sw_div(ui, sw_s.pointer(&s->row), sw_s.gap_px(0), sw_s.h_px(40)) {
        sw_label(ui, "one", sw_s.h_px(20), sw_s.pointer(&s->label));
        if (sw_btn(ui, "two", sw_s.h_px(20), sw_s.pointer(&s->btn)))
            s->inner++;
    }
    if (!s->disabled)
        sw_space(ui, 40, 20, sw_s.pointer(&s->space));
    sw_div(ui, sw_s.h_px(20), sw_s.overflow_y_auto) {
        sw_space(ui, 40, s->changes, sw_s.pointer(&s->dial));
    }
}

static void test_clicks(void) {
    struct pointer_state s = { .changes = 20 };
    sw_app app = {
        .draw = clicks_draw,
        .state = &s,
        .width = 144,
        .height = 112,
    };
    sw_ui ui;
    uint32_t pixels[144 * 112];
    CHECK(ui_init(&ui, &app));
    settle(&ui, pixels);

    /* A button still says when it's clicked, and so does its pointer. */
    move_to(&ui, 20, 38);
    press(&ui);
    let_go(&ui);
    ui_render(&ui, pixels, 144, 112);
    CHECK(s.inner == 1 && s.btn.clicked && s.btn.over);
    CHECK(s.row.over && !s.row.clicked && !s.label.over);
    settle(&ui, pixels);
    CHECK(!s.btn.clicked && s.inner == 1);

    /* Right and middle clicks, on the button and then on the space. */
    for (int button = UI_RIGHT; button <= UI_MIDDLE; button++) {
        move_to(&ui, 20, 38);
        CHECK(ui_side_button(&ui, button, true));
        settle(&ui, pixels);
        CHECK(s.btn.right_down == (button == UI_RIGHT));
        CHECK(s.btn.middle_down == (button == UI_MIDDLE));
        CHECK(!s.btn.down && !s.btn.right_clicked);
        CHECK(ui_side_button(&ui, button, false));
        ui_render(&ui, pixels, 144, 112);
        CHECK(s.btn.right_clicked == (button == UI_RIGHT));
        CHECK(s.btn.middle_clicked == (button == UI_MIDDLE));
        CHECK(!s.btn.clicked && !s.row.right_clicked && s.inner == 1);
        CHECK(ui.acted && settle(&ui, pixels) == 1);
        CHECK(!s.btn.right_down && !s.btn.right_clicked);

        /* Pressed there, let go elsewhere: a drag and no click. */
        CHECK(ui_side_button(&ui, button, true));
        CHECK(move_to(&ui, 30, 58));
        CHECK(ui_side_button(&ui, button, false));
        ui_render(&ui, pixels, 144, 112);
        CHECK(!s.btn.right_clicked && !s.btn.middle_clicked);
        CHECK(!s.space.right_clicked && !s.space.middle_clicked);
        CHECK(s.btn.dragged && s.btn.dx == 10 && s.btn.dy == 20);
        settle(&ui, pixels);
    }

    /* Two quick clicks are a double one, and a third starts again. */
    bool doubles[] = { false, true, false, true, false };
    uint32_t times[] = { 5000, 5300, 5500, 5900, 9000 };
    for (int i = 0; i < 5; i++) {
        press(&ui);
        ui_release(&ui, ui.pressed, times[i]);
        ui_render(&ui, pixels, 144, 112);
        CHECK(s.space.clicked && s.space.double_clicked == doubles[i]);
        CHECK(!s.space.dragged);
        settle(&ui, pixels);
        CHECK(!s.space.double_clicked);
    }

    /* A drag's steps add up between frames and are told once. */
    press(&ui);
    settle(&ui, pixels);
    move_to(&ui, 32, 58);
    ui_render(&ui, pixels, 144, 112);
    CHECK(s.space.dx == 2 && s.space.dy == 0 && !s.space.dragged);
    move_to(&ui, 34, 58);
    move_to(&ui, 37, 57);
    ui_render(&ui, pixels, 144, 112);
    CHECK(s.space.dx == 5 && s.space.dy == -1 && s.space.dragged);
    ui_render(&ui, pixels, 144, 112);
    CHECK(s.space.dx == 0 && s.space.dragged);
    let_go(&ui);
    settle(&ui, pixels);
    CHECK(!s.space.dragged);

    /* A second press cannot take the first drag's movement. */
    move_to(&ui, 20, 58);
    press(&ui);
    move_to(&ui, 30, 58);
    CHECK(ui_side_button(&ui, UI_RIGHT, true));
    CHECK(ui_side_button(&ui, UI_RIGHT, false));
    ui_render(&ui, pixels, 144, 112);
    CHECK(s.space.down && s.space.right_down && s.space.dragged &&
          s.space.dx == 10);
    let_go(&ui);
    settle(&ui, pixels);

    for (int button = UI_RIGHT; button <= UI_MIDDLE; button++) {
        move_to(&ui, 20, 58);
        CHECK(ui_side_button(&ui, button, true));
        move_to(&ui, 20, 38);
        press(&ui);
        move_to(&ui, 21, 38);
        ui_render(&ui, pixels, 144, 112);
        CHECK(s.space.dragged && s.space.dy == -20);
        CHECK(!s.btn.dragged && s.btn.dy == 0 && s.btn.dx == 1);
        s.disabled = true;
        settle(&ui, pixels);
        s.disabled = false;
        settle(&ui, pixels);
        CHECK(!s.space.right_down && !s.space.middle_down && s.btn.down);
        move_to(&ui, 20, 58);
        CHECK(!ui_side_button(&ui, button, false));
        let_go(&ui);
        ui_render(&ui, pixels, 144, 112);
        CHECK(!s.space.right_clicked && !s.space.middle_clicked);
        CHECK(s.btn.down && s.btn.dragged);
        settle(&ui, pixels);
        CHECK(!s.btn.down);
    }
    move_to(&ui, 37, 57);
    settle(&ui, pixels);

    /* The wheel, with what is held at that moment. */
    CHECK(ui_mods(&ui, UI_SHIFT | UI_ALT) && !ui_mods(&ui, UI_SHIFT | UI_ALT));
    CHECK(ui_wheel(&ui, 0, 1) && ui_wheel(&ui, -2, 0.5f));
    ui_mods(&ui, 0);
    ui_render(&ui, pixels, 144, 112);
    CHECK(s.space.wheel_x == -2 && s.space.wheel_y == 1.5f);
    CHECK(s.space.shift && s.space.alt && !s.space.ctrl);
    settle(&ui, pixels);
    CHECK(s.space.wheel_x == 0 && s.space.wheel_y == 0 && !s.space.shift);
    /* The same on the div behind the label, which has its own. */
    move_to(&ui, 20, 18);
    CHECK(ui_wheel(&ui, 0, 1));
    ui_render(&ui, pixels, 144, 112);
    CHECK(s.label.wheel_y == 1 && s.row.wheel_y == 0 && s.row.over);
    settle(&ui, pixels);

    /* A list that scrolls keeps the wheel; one that needn't lets it by. */
    move_to(&ui, 20, 90);
    settle(&ui, pixels);
    CHECK(ui_wheel(&ui, 0, 1));
    settle(&ui, pixels);
    s.changes = 60;
    settle(&ui, pixels);
    CHECK(!ui_wheel(&ui, 0, 1) && ui_wheel(&ui, 1, 0));
    settle(&ui, pixels);

    /* Outside the window, nothing is over or down. */
    press(&ui);
    settle(&ui, pixels);
    CHECK(s.dial.down);
    ui_leave(&ui);
    settle(&ui, pixels);
    CHECK(!s.dial.down && !s.dial.over && !ui_mods(&ui, UI_CTRL));
    ui_free(&ui);
}

struct sized_state {
    sw_rect full, fixed, grown, plain, chased, squeezed;
    int draws, chase;
};

static sw_rect box(sw_ui *ui, sw_style style) {
    return sw_space(ui, 30, 10, sw_s.bg.primary, style);
}

static void sized_draw(sw_ui *ui, void *data) {
    struct sized_state *s = data;
    s->draws++;
    s->plain = box(ui, SW_STYLE());
    s->full = box(ui, SW_STYLE(sw_s.w_full, sw_s.bg.error));
    sw_fill(ui, s->full, 0, sw_c.success);
    s->fixed = box(ui, SW_STYLE(sw_s.w_px(50), sw_s.h_px(20)));
    sw_div(ui, sw_s.flex_row, sw_s.gap_px(0)) {
        box(ui, SW_STYLE());
        s->grown = box(ui, sw_s.grow(1));
    }
    /* Wider than the window, it still leaves room for what is beside it. */
    sw_div(ui, sw_s.flex_row, sw_s.gap_px(0)) {
        s->squeezed = sw_space(ui, 500, 10, sw_s.flex_1);
        sw_space(ui, 40, 10);
    }
    if (s->chase) /* never settles */
        s->chased =
            sw_space(ui, 10, 5, sw_s.w_full, sw_s.h_px(s->chased.h ? 0 : 5));
}

/* sw_space returns the size its styles gave it. */
static void test_sized_space(void) {
    struct sized_state s = { 0 };
    sw_app app = {
        .draw = sized_draw,
        .state = &s,
        .width = 144,
        .height = 112,
    };
    sw_ui ui;
    uint32_t pixels[144 * 112];
    CHECK(ui_init(&ui, &app));
    ui_render(&ui, pixels, 144, 112);
    CHECK(s.plain.w == 30 && s.plain.h == 10);
    CHECK(s.fixed.w == 50 && s.fixed.h == 20); /* known at once */
    CHECK(ui.acted && settle(&ui, pixels) == 1);
    CHECK(s.full.w == 128 && s.full.h == 10 && s.grown.w == 98 &&
          s.squeezed.w == 88);
    CHECK(pixels[30 * 144 + 130] == ui.theme->colors[SW_SUCCESS]);
    CHECK(settle(&ui, pixels) == 1);

    /* A new window size takes one more frame each time. */
    for (int i = 1; i < 8; i++) {
        ui.width = 144 - i;
        CHECK(settle(&ui, pixels) == 2 && s.full.w == 128 - i);
    }
    s.chase = 1;
    CHECK(settle(&ui, pixels) < 10);
    ui_free(&ui);
}

struct made_state {
    bool second, off;
    int runs, count;
    int *kept, *kept2;
    sw_look look;
    sw_pointer outer, inner;
};

static void made(sw_ui *ui, sw_style style) {
    sw_pointer p;
    sw_space(ui, 20, 10, sw_s.press(&p), style, sw_s.bg.transparent);
}

static void made_draw(sw_ui *ui, void *data) {
    struct made_state *s = data;
    s->runs++;
    /* The one above comes and goes; an id keeps them apart. */
    for (int i = s->second ? 0 : 1; i < 2; i++) {
        sw_space(ui, 10, 10, sw_s.id(i ? "b" : "a"));
        *(i ? &s->kept : &s->kept2) = sw_state(ui, int);
    }
    sw_div(ui, sw_s.bg.primary, sw_s.pointer(&s->outer)) {
        s->look =
            sw_look_of(ui, SW_STYLE(sw_s.error, sw_s.lg, sw_s.disabled(s->off),
                                    sw_s.rounded.xl));
        made(ui, SW_STYLE(sw_s.pointer(&s->inner), sw_s.error,
                          sw_s.disabled(s->off)));
        if (sw_btn(ui, "press"))
            s->count++;
    }
}

/* What a control of your own is made of. */
static void test_made(void) {
    struct made_state s = { 0 };
    sw_app app = {
        .draw = made_draw,
        .state = &s,
        .width = 144,
        .height = 112,
    };
    sw_ui ui;
    uint32_t pixels[144 * 112];
    const uint32_t *c;
    CHECK(ui_init(&ui, &app));
    c = ui.theme->colors;
    settle(&ui, pixels);

    CHECK(s.look.has_bg && s.look.bg == c[SW_ERROR] && s.look.lg);
    CHECK(s.look.bg_content == c[SW_ERROR_CONTENT] && !s.look.disabled);
    CHECK(s.look.surface == c[SW_PRIMARY] &&
          s.look.content == c[SW_PRIMARY_CONTENT]);
    CHECK(s.look.radius == 12 && !s.look.has_text && !s.look.sm);
    CHECK(pixels[30 * 144 + 12] == c[SW_PRIMARY]); /* transparent */
    CHECK(sw_mix(0xff000000, 0xffffffff, 0) == 0xff000000);
    CHECK(sw_mix(0xff000000, 0xffffffff, 2) == 0xffffffff);

    /* Memory starts empty, follows the control and goes with it. */
    int *kept = s.kept;
    CHECK(kept && !*kept);
    *kept = 7;
    s.second = true;
    settle(&ui, pixels);
    CHECK(s.kept == kept && *kept == 7 && s.kept2 && !*s.kept2);
    *s.kept2 = 9;
    s.second = false;
    settle(&ui, pixels);
    CHECK(ui.memory_count == 1 && s.kept == kept && *kept == 7);
    s.second = true;
    settle(&ui, pixels);
    CHECK(!*s.kept2);
    s.second = false;
    settle(&ui, pixels);

    /* The caller's pointer and the control's own both hear of it. */
    move_to(&ui, 20, 28);
    settle(&ui, pixels);
    CHECK(s.inner.over && s.outer.over);
    s.off = true;
    settle(&ui, pixels);
    CHECK(!s.inner.over && s.look.disabled);

    /* Moving onto a button draws once, and over it not at all. A click
     * is on screen in the same frame. */
    move_to(&ui, 60, 50);
    settle(&ui, pixels);
    s.runs = 0;
    CHECK(!move_to(&ui, 62, 51));
    press(&ui);
    ui_render_settled(&ui, pixels, 144, 112, NULL);
    let_go(&ui);
    ui_render_settled(&ui, pixels, 144, 112, NULL);
    CHECK(s.count == 1 && !ui.acted);
    /* A right click on it is the div's. */
    CHECK(ui_side_button(&ui, UI_RIGHT, true));
    CHECK(ui_side_button(&ui, UI_RIGHT, false));
    ui_render(&ui, pixels, 144, 112);
    CHECK(s.outer.right_clicked && s.count == 1);
    ui_free(&ui);
}

struct reorder_state {
    bool reverse, replace;
    sw_pointer pointers[64];
    int widths[64];
};

static void reorder_draw(sw_ui *ui, void *data) {
    struct reorder_state *s = data;
    for (int i = 0; i < 64; i++) {
        int k = s->reverse ? 63 - i : i;
        sw_key(ui, k + (s->replace ? 64 : 0)) {
            sw_div(ui, sw_s.w_px(40 + k)) {
                sw_rect r = sw_space(ui, 1, 6, sw_s.w_full,
                                     sw_s.pointer(&s->pointers[k]));
                s->widths[k] = r.w;
                sw_space_end(ui);
            }
        }
    }
}

static void test_reorder(void) {
    struct reorder_state s = { 0 };
    sw_app app = {
        .draw = reorder_draw,
        .state = &s,
        .width = 144,
        .height = 960,
    };
    sw_ui ui;
    uint32_t pixels[144 * 960];
    CHECK(ui_init(&ui, &app));
    ui_render_settled(&ui, pixels, 144, 960, NULL);
    CHECK(!ui.hit_lookup.slots && !ui.size_lookup.slots);
    move_to(&ui, 10, 10);
    press(&ui);
    let_go(&ui);
    s.reverse = true;
    ui_render(&ui, pixels, 144, 960);
    CHECK(ui.hit_lookup.mask && ui.size_lookup.mask);
    CHECK(s.pointers[0].clicked && !s.pointers[63].clicked);
    for (int i = 0; i < 64; i++)
        CHECK(s.widths[i] == 40 + i);
    s.replace = true;
    ui_render(&ui, pixels, 144, 960);
    for (int i = 0; i < 64; i++)
        CHECK(s.widths[i] == 1 && !s.pointers[i].clicked);
    ui_free(&ui);
}

struct kept_state {
    bool other, hidden;
    int counts[3];
    float number;
};

static void kept_draw(sw_ui *ui, void *data) {
    struct kept_state *s = data;
    for (int i = 0; i < 3; i++) {
        if (i == 0 && s->hidden)
            continue;
        sw_key(ui, i) {
            sw_div(ui) {
                if (i == 2 && s->other) {
                    s->number = *sw_state(ui, float);
                } else {
                    int *n = sw_state(ui, int);
                    if (!*n)
                        *n = 10 + i;
                    s->counts[i] = *n;
                }
                sw_progress(ui, 0, sw_s.w_full);
                /* On the div, not on the bar. */
                sw_fill(ui, (sw_rect){ 0, 0, 4, 2 }, 0, sw_c.error);
            }
        }
    }
    sw_space(ui, 20, 20);
    sw_space_end(ui);
    sw_fill(ui, (sw_rect){ 0, 0, 3, 3 }, 0, sw_c.success);
}

static void test_kept(void) {
    struct kept_state s = { 0 };
    sw_app app = {
        .draw = kept_draw,
        .state = &s,
        .width = 144,
        .height = 112,
    };
    sw_ui ui;
    uint32_t pixels[144 * 112];
    CHECK(ui_init(&ui, &app));
    settle(&ui, pixels);
    CHECK(pixels[0] == ui.theme->colors[SW_SUCCESS]); /* the window's */
    CHECK(s.counts[0] == 10 && s.counts[1] == 11 && s.counts[2] == 12);
    s.hidden = true;
    settle(&ui, pixels);
    CHECK(s.counts[1] == 11 && s.counts[2] == 12 && ui.memory_count == 2);
    /* Another type of the same size starts as 0, not as the int's bits. */
    s.other = true;
    s.number = 1;
    settle(&ui, pixels);
    CHECK(s.number == 0 && ui.memory_count == 2);
    ui_free(&ui);
}

/* Each item ends with a drawing that is still open when the next begins. */
static void spaced_draw(sw_ui *ui, void *data) {
    struct kept_state *s = data;
    for (int i = 0; i < 3; i++) {
        if (i == 1 && s->hidden)
            continue;
        sw_key(ui, i) {
            int *n = sw_state(ui, int);
            if (!*n)
                *n = 10 * ++s->number;
            s->counts[i] = *n;
            sw_space(ui, 4, 4);
        }
    }
}

static void test_kept_spaces(void) {
    struct kept_state s = { 0 };
    sw_app app = {
        .draw = spaced_draw,
        .state = &s,
        .width = 144,
        .height = 112,
    };
    sw_ui ui;
    uint32_t pixels[144 * 112];
    CHECK(ui_init(&ui, &app));
    settle(&ui, pixels);
    CHECK(s.counts[0] == 10 && s.counts[1] == 20 && s.counts[2] == 30);
    s.hidden = true;
    settle(&ui, pixels);
    CHECK(s.counts[0] == 10 && s.counts[2] == 30 && ui.memory_count == 2);
    ui_free(&ui);
}

struct control_state {
    bool box, toggle, open, off, cached;
    int radio, tab, steps, changes;
    float x, y;
};

/* Each row is 20 px and there are no gaps, so a test knows where to click. */
static void controls_draw(sw_ui *ui, void *data) {
    static const char *const names[] = { "a", "b" };
    struct control_state *s = data;
    sw_style off = sw_s.disabled(s->off), h = sw_s.h_px(20);

    sw_div(ui, sw_s.gap(0), s->cached ? sw_s.cache(1) : sw_s.gap(0)) {
        s->changes += sw_checkbox(ui, "box", &s->box, h, off);
        s->changes += sw_toggle(ui, "toggle", &s->toggle, h, off);
        sw_div(ui, sw_s.flex_row, sw_s.gap(0)) {
            for (int i = 0; i < 2; i++)
                s->changes +=
                    sw_radio(ui, "", &s->radio, i + 5, h, sw_s.w_px(20), off);
        }
        s->changes += sw_tabs(ui, names, 2, &s->tab, sw_s.sm, sw_s.primary,
                              sw_s.p(0), off);
        s->changes += sw_stepper(ui, &s->steps, 0, 5, 2, sw_s.sm, off);
    }
}

static void click_at(sw_ui *ui, uint32_t *pixels, int x, int y) {
    move_to(ui, x, y);
    press(ui);
    settle(ui, pixels);
    let_go(ui);
    settle(ui, pixels);
}

/* A part of the UI with state of its own, which can be there twice. */
static void section(sw_ui *ui, const char *title, int **seen) {
    bool *open = sw_state(ui, bool);
    int *clicks = sw_state(ui, int);

    if (sw_btn(ui, title, sw_s.h_px(20))) {
        *open = !*open;
        ++*clicks;
    }
    if (*open)
        sw_label(ui, "Here is some more.");
    *seen = clicks;
}

struct section_state {
    bool div;
    int *clicks[2];
};

static void section_draw(sw_ui *ui, void *data) {
    struct section_state *s = data;

    if (s->div) {
        sw_div(ui, sw_s.gap(0)) {
            section(ui, "one", &s->clicks[0]);
            section(ui, "two", &s->clicks[1]);
        }
    } else {
        section(ui, "one", &s->clicks[0]);
        section(ui, "two", &s->clicks[1]);
    }
}

/* A function that is called twice, in a div or straight in the window. */
static void test_state_section(void) {
    struct section_state s = { 0 };
    sw_app app = {
        .draw = section_draw,
        .state = &s,
        .width = 144,
        .height = 112,
        .style = sw_s.gap(0),
    };
    sw_ui ui;
    uint32_t pixels[144 * 112];
    CHECK(ui_init(&ui, &app));
    for (int div = 0; div < 2; div++) {
        s.div = div;
        settle(&ui, pixels);
        CHECK(ui.memory_count == 4 && ui.count == 3 + div);
        CHECK(!*s.clicks[0] && !*s.clicks[1]);
        click_at(&ui, pixels, 40, 38); /* the second button */
        CHECK(!*s.clicks[0] && *s.clicks[1] == 1 && ui.count == 4 + div);
        click_at(&ui, pixels, 40, 18);
        CHECK(*s.clicks[0] == 1 && *s.clicks[1] == 1 && ui.count == 5 + div);
        click_at(&ui, pixels, 40, 18);
        CHECK(*s.clicks[0] == 2 && *s.clicks[1] == 1 && ui.count == 4 + div);
    }
    ui_free(&ui);
}

struct pair {
    int a, b;
};

struct places_state {
    bool hidden;
    int *a, *b, *window, *same[2], *many[100];
    float *c;
    struct pair *pair;
};

static void places_draw(sw_ui *ui, void *data) {
    struct places_state *s = data;

    if (s->hidden)
        return;
    s->window = sw_state(ui, int);
    sw_div(ui) {
        s->a = sw_state(ui, int);
        s->b = sw_state(ui, int);
        s->c = sw_state(ui, float);
        s->pair = sw_state(ui, struct pair);
        /* clang-format off */
        s->same[0] = sw_state(ui, int); s->same[1] = sw_state(ui, int);
        /* clang-format on */
    }
    if (!*s->a) {
        *s->window = 1;
        *s->a = 2;
        *s->b = 3;
        *s->c = 4;
        *s->pair = (struct pair){ 5, 6 };
        *s->same[0] = 7;
        *s->same[1] = 8;
    }
    /* What was given out stays good as more is added. */
    for (int i = 0; i < 100; i++) {
        s->many[i] = sw_state(ui, int);
        *s->many[i] += i;
    }
    CHECK(*s->window == 1 && *s->a == 2 && *s->b == 3 && *s->c == 4);
    CHECK(s->pair->a == 5 && s->pair->b == 6);
    CHECK(*s->same[0] == 7 && *s->same[1] == 8);
}

/* As many as you like in one place, of any type, until they aren't asked for.
 */
static void test_state_places(void) {
    struct places_state s = { 0 };
    sw_app app = {
        .draw = places_draw,
        .state = &s,
        .width = 144,
        .height = 112,
    };
    sw_ui ui;
    uint32_t pixels[144 * 112];
    CHECK(ui_init(&ui, &app));
    ui_render(&ui, pixels, 144, 112);
    int *a = s.a;
    ui_render(&ui, pixels, 144, 112);
    CHECK(ui.memory_count == 107 && s.a == a);
    for (int i = 0; i < 100; i++)
        CHECK(*s.many[i] == 2 * i);
    s.hidden = true;
    ui_render(&ui, pixels, 144, 112);
    CHECK(ui.memory_count == 0);
    s.hidden = false;
    ui_render(&ui, pixels, 144, 112);
    CHECK(*s.many[99] == 99); /* it began at 0 again */
    ui_free(&ui);
}

struct items_state {
    bool keyed;
    int first;
    int seen[3];
};

static void items_draw(sw_ui *ui, void *data) {
    struct items_state *s = data;

    for (int i = s->first; i < 3; i++) {
        int *n;
        if (s->keyed) {
            sw_key(ui, i)
                n = sw_state(ui, int);
        } else {
            /* A div for each is counted in the same way, so it's no help. */
            sw_div(ui)
                n = sw_state(ui, int);
        }
        if (!*n)
            *n = 10 + i;
        s->seen[i] = *n;
    }
}

/* When the first of three goes, a key keeps the others' own. Without one they
 * go by their order, so each gets what the one before it had. */
static void test_state_items(void) {
    for (int keyed = 0; keyed < 2; keyed++) {
        struct items_state s = { .keyed = keyed };
        sw_app app = {
            .draw = items_draw,
            .state = &s,
            .width = 144,
            .height = 112,
        };
        sw_ui ui;
        uint32_t pixels[144 * 112];
        CHECK(ui_init(&ui, &app));
        ui_render(&ui, pixels, 144, 112);
        CHECK(s.seen[0] == 10 && s.seen[1] == 11 && s.seen[2] == 12);
        s.first = 1;
        ui_render(&ui, pixels, 144, 112);
        CHECK(s.seen[1] == (keyed ? 11 : 10) && s.seen[2] == (keyed ? 12 : 11));
        CHECK(ui.memory_count == 2);
        ui_free(&ui);
    }
}

struct space_state {
    bool above, end;
    int *own[2], *after, *key[2];
};

static void space_draw(sw_ui *ui, void *data) {
    struct space_state *s = data;

    for (int i = s->above ? 0 : 1; i < 2; i++) {
        sw_space(ui, 10, 10, sw_s.id(i ? "b" : "a"));
        s->own[i] = sw_state(ui, int);
    }
    /* The space is still open here, but the key is closer. */
    for (int i = s->above ? 0 : 1; i < 2; i++)
        sw_key(ui, i)
            s->key[i] = sw_state(ui, int);
    sw_space_end(ui);
    s->after = sw_state(ui, int);
}

/* Right after a sw_space it is the space's; after a sw_key or sw_space_end, not
 * any more. */
static void test_state_space(void) {
    struct space_state s = { .above = true };
    sw_app app = {
        .draw = space_draw,
        .state = &s,
        .width = 144,
        .height = 112,
    };
    sw_ui ui;
    uint32_t pixels[144 * 112];
    CHECK(ui_init(&ui, &app));
    ui_render(&ui, pixels, 144, 112);
    *s.own[0] = 1;
    *s.own[1] = 2;
    *s.key[0] = 3;
    *s.key[1] = 4;
    *s.after = 5;
    s.above = false;
    ui_render(&ui, pixels, 144, 112);
    CHECK(*s.own[1] == 2 && *s.key[1] == 4 && *s.after == 5);
    CHECK(ui.memory_count == 3);
    ui_free(&ui);
}

struct appear_state {
    bool on;
    char text[8];
    int volume;
};

static void appear_draw(sw_ui *ui, void *data) {
    struct appear_state *s = data;

#define EXTRA() (s->on ? *sw_state(ui, int) : 0)
    /* On the same lines as the widgets, which is the hardest case. */
    /* clang-format off */
    EXTRA(); sw_input(ui, s->text, sizeof s->text, sw_s.h_px(28)); EXTRA();
    EXTRA(); sw_range(ui, &s->volume, sw_s.w_px(120)); EXTRA();
    /* clang-format on */
#undef EXTRA
}

/* No widget becomes another one when state comes or goes. */
static void test_state_identity(void) {
    struct appear_state s = { 0 };
    sw_app app = {
        .draw = appear_draw,
        .state = &s,
        .width = 144,
        .height = 112,
    };
    sw_ui ui;
    uint32_t pixels[144 * 112];
    CHECK(ui_init(&ui, &app));
    settle(&ui, pixels);
    int count = ui.count;
    uint64_t field = ui_widget_at(&ui, 40, 20);
    uint64_t range = ui_widget_at(&ui, 40, 54);
    CHECK(field && range && field != range);

    ui_point(&ui, field, 40, 20, false);
    s.on = true;
    ui_edit(&ui, (struct edit_event){ .text = "x" });
    settle(&ui, pixels);
    CHECK(!strcmp(s.text, "x"));
    CHECK(ui.focus == field && ui.count == count && ui.memory_count == 5);
    CHECK(ui_widget_at(&ui, 40, 20) == field);
    CHECK(ui_widget_at(&ui, 40, 54) == range);

    /* A drag that is under way when the state goes, and when it returns. */
    move_to(&ui, 18, 54);
    press(&ui);
    settle(&ui, pixels);
    s.on = false;
    move_to(&ui, 68, 54);
    settle(&ui, pixels);
    CHECK(NEAR(s.volume, 50));
    s.on = true;
    move_to(&ui, 128, 54);
    settle(&ui, pixels);
    CHECK(s.volume == 100);
    let_go(&ui);
    ui_free(&ui);
}

static void test_controls(void) {
    struct control_state s = { .radio = 9, .steps = 1 };
    sw_app app = {
        .draw = controls_draw,
        .state = &s,
        .width = 144,
        .height = 144,
    };
    sw_ui ui;
    uint32_t pixels[144 * 144];
    CHECK(ui_init(&ui, &app));
    settle(&ui, pixels);

    for (int cached = 0; cached < 2; cached++) {
        s = (struct control_state){ .radio = 9, .steps = 1, .cached = cached };
        settle(&ui, pixels);
        click_at(&ui, pixels, 12, 18); /* the box */
        CHECK(s.box && s.changes == 1);
        click_at(&ui, pixels, 40, 18); /* its text */
        CHECK(!s.box && s.changes == 2);
        click_at(&ui, pixels, 40, 38);
        CHECK(s.toggle && s.changes == 3);
        click_at(&ui, pixels, 38, 58);
        CHECK(s.radio == 6 && s.changes == 4);
        click_at(&ui, pixels, 38, 58); /* it was picked already */
        CHECK(s.radio == 6 && s.changes == 4);
        click_at(&ui, pixels, 18, 58);
        CHECK(s.radio == 5 && s.changes == 5);
        click_at(&ui, pixels, 110, 78);
        CHECK(s.tab == 1 && s.changes == 6);
        /* 1 to 3 to 5, and there it stops; then to 3, 1 and 0. */
        int up[] = { 3, 5, 5 }, down[] = { 3, 1, 0, 0 };
        for (int i = 0; i < 3; i++) {
            click_at(&ui, pixels, 126, 100);
            CHECK(s.steps == up[i]);
        }
        for (int i = 0; i < 4; i++) {
            click_at(&ui, pixels, 18, 100);
            CHECK(s.steps == down[i]);
        }
        CHECK(s.changes == 11);
        s.off = true;
        settle(&ui, pixels);
        int spots[][2] = {
            { 12, 18 }, { 12, 38 }, { 38, 58 }, { 18, 78 }, { 126, 100 }
        };
        for (int i = 0; i < 5; i++)
            click_at(&ui, pixels, spots[i][0], spots[i][1]);
        CHECK(s.changes == 11);
    }
    ui_free(&ui);
}

static void pad_draw(sw_ui *ui, void *data) {
    struct control_state *s = data;
    s->changes += sw_pad(ui, &s->x, &s->y, sw_s.w_px(116),
                         sw_s.h_px(56)); /* the dot goes 100 by 40 */
    if (sw_collapse(ui, "more", &s->open, sw_s.sm))
        sw_space(ui, 10, 10, sw_s.bg.success);
}

static void test_pad(void) {
    struct control_state s = { .x = 0.5f, .y = 0.5f };
    sw_app app = { .draw = pad_draw, .state = &s, .width = 144, .height = 112 };
    sw_ui ui;
    uint32_t pixels[144 * 112];
    CHECK(ui_init(&ui, &app));
    settle(&ui, pixels);
    CHECK(pixels[36 * 144 + 66] == ui.theme->colors[SW_PRIMARY]);
    move_to(&ui, 8 + 8 + 25, 8 + 8 + 10);
    press(&ui);
    settle(&ui, pixels);
    CHECK(NEAR(s.x, 0.25f) && NEAR(s.y, 0.75f) && s.changes == 1);
    move_to(&ui, 143, 111); /* past the corner */
    settle(&ui, pixels);
    CHECK(NEAR(s.x, 1) && NEAR(s.y, 0));
    let_go(&ui);
    settle(&ui, pixels);
    int count = ui.count;
    click_at(&ui, pixels, 60, 84);
    CHECK(s.open && ui.count == count + 1);
    click_at(&ui, pixels, 60, 84);
    CHECK(!s.open && ui.count == count);
    ui_free(&ui);
}

static void shapes_draw(sw_ui *ui, void *data) {
    (void)data;
    sw_space(ui, 40, 40);
    sw_line(ui, 5, 10, 35, 10, 4, sw_c.primary);
    sw_arc(ui, (sw_rect){ 0, 0, 40, 40 }, 6, 0, 0.25f, sw_c.error);
    sw_arc(ui, (sw_rect){ 0, 0, 40, 40 }, 6, 0.5f, 0.5f, sw_c.error);
}

static void test_shapes(void) {
    sw_app app = { .draw = shapes_draw, .width = 144, .height = 112 };
    sw_ui ui;
    uint32_t pixels[144 * 112];
    CHECK(ui_init(&ui, &app));
    settle(&ui, pixels);
#define AT(x, y) pixels[((y) + 8) * 144 + (x) + 8]
    const uint32_t *c = ui.theme->colors;
    CHECK(AT(12, 9) == c[SW_PRIMARY] && AT(12, 10) == c[SW_PRIMARY]);
    CHECK(AT(12, 6) == c[SW_BASE_100] && AT(12, 13) == c[SW_BASE_100]);
    /* The top right quarter, and nothing for the empty one. */
    CHECK(AT(32, 8) == c[SW_ERROR] && AT(36, 19) == c[SW_ERROR]);
    CHECK(AT(32, 32) == c[SW_BASE_100] && AT(20, 37) == c[SW_BASE_100]);
    CHECK(AT(7, 32) == c[SW_BASE_100]);
#undef AT
    ui_free(&ui);
}

/* As large as an app can ask for, such as to fill all that is to the right. */
static void far_draw(sw_ui *ui, void *data) {
    (void)data;
    sw_space(ui, 40, 40);
    sw_fill(ui, (sw_rect){ 1, 0, INT_MAX, 4 }, 0, sw_c.primary);
    sw_fill(ui, (sw_rect){ -2000000000, 8, INT_MAX, 4 }, 0, sw_c.error);
    sw_line(ui, -2e9f, 18, 2e9f, 18, 4, sw_c.info);
    sw_clip(ui, (sw_rect){ 20, 24, INT_MAX, INT_MAX }, 0) {
        sw_fill(ui, (sw_rect){ INT_MIN, 24, INT_MAX, 4 }, 0, sw_c.error);
        sw_fill(ui, (sw_rect){ 0, 24, INT_MAX, INT_MAX }, 0, sw_c.success);
    }
}

static void test_far_shapes(void) {
    sw_app app = { .draw = far_draw, .width = 64, .height = 64 };
    for (unsigned scale = 120; scale <= 240; scale += 30) {
        int size = scale_length(64, scale);
        uint32_t *pixels = malloc(sizeof *pixels * (size_t)size * (size_t)size);
        sw_ui ui;
        CHECK(pixels && ui_init(&ui, &app));
        ui.scale120 = scale;
        ui_render(&ui, pixels, size, size);
#define AT(x, y)                                                               \
    pixels[scale_length((y) + 8, scale) * size + scale_length((x) + 8, scale)]
        const uint32_t *c = ui.theme->colors;
        CHECK(AT(-2, 2) == c[SW_BASE_100] && AT(2, 2) == c[SW_PRIMARY]);
        CHECK(AT(54, 2) == c[SW_PRIMARY]);
        CHECK(AT(-7, 10) == c[SW_ERROR] && AT(54, 10) == c[SW_ERROR]);
        CHECK(AT(-7, 18) == c[SW_INFO] && AT(54, 18) == c[SW_INFO]);
        CHECK(AT(18, 30) == c[SW_BASE_100] && AT(22, 30) == c[SW_SUCCESS]);
        CHECK(AT(54, 54) == c[SW_SUCCESS]);
#undef AT
        ui_free(&ui);
        free(pixels);
    }
}

static void paths_draw(sw_ui *ui, void *data) {
    (void)data;
    /* Every letter a path can have: absolute, then the same relative. */
    sw_space(ui, 200, 80);
    const char *paths[] = {
        "M4 4L20 4H12V12C12 20 20 20 20 12S12 4 4 12Q4 20 12 20T20 20A3 3 0 0 "
        "0 20 14Z",
        "m4 4 16 0h-8v8c0 8 8 8 8 0s-8-8-16 0q0 8 8 8t8 0a3 3 0 000-6z",
    };
    for (int i = 0; i < 2; i++) {
        sw_rect r = { i * 100, 0, 80, 80 };
        /* See-through, so a line drawn twice would show. */
        sw_path_argb(ui, r, paths[i], 24, 6, 0x80ffffff);
    }
}

static void icons_draw(sw_ui *ui, void *data) {
    (void)data;
    sw_div(ui, sw_s.flex_row, sw_s.items.center) {
        sw_icon(ui, sw_icon_wifi, sw_s.sm);
        sw_icon(ui, sw_icon_cloud_rain, sw_s.text.info);
        sw_icon(ui, sw_icon_battery_charging, sw_s.lg);
        sw_icon(ui, sw_icon_settings, sw_s.text.muted);
        sw_icon(ui, sw_icon_arrow_right);
        sw_icon(ui, sw_icon_music, sw_s.w(12), sw_s.h(12), sw_s.bg.primary,
                sw_s.rounded.lg);
    }
    sw_div(ui, sw_s.flex_row, sw_s.items.center) {
        sw_btn(ui, "Save", sw_s.icon(sw_icon_save), sw_s.primary);
        sw_btn(ui, "Delete", sw_s.icon(sw_icon_trash_2), sw_s.sm, sw_s.error,
               sw_s.outline);
        sw_btn(ui, "Next", sw_s.icon(sw_icon_x), sw_s.lg, sw_s.disabled(true));
        sw_btn(ui, "", sw_s.icon(sw_icon_search));
    }
    sw_btn(ui, "Folder", sw_s.icon(sw_icon_folder), sw_s.w_full,
           sw_s.text.left);
    paths_draw(ui, NULL);
}

static void test_paths(void) {
    enum { W = 240, H = 100 };
    sw_app app = { .draw = paths_draw, .width = W, .height = H };
    sw_ui ui;
    uint32_t *pixels = malloc(sizeof *pixels * W * H);
    CHECK(ui_init(&ui, &app));
    ui_render_settled(&ui, pixels, W, H, NULL);
    int differ = 0, lit = 0;
    for (int y = 0; y < H; y++) {
        for (int x = 8; x < 88; x++) {
            uint32_t a = pixels[y * W + x];
            uint32_t b = pixels[y * W + x + 100];
            /* Rounding may differ in the last bits. */
            differ += abs((int)(a & 255) - (int)(b & 255)) > 2;
            lit += (a & 255) > 100;
        }
    }
    CHECK(differ == 0 && lit > 500);
    free(pixels);
    ui_free(&ui);
}

static void textarea_draw(sw_ui *ui, void *data) {
    (void)data;
    static char text[2][160] = { "Shopping\n- milk\n- a very long loaf of "
                                 "bread, sliced\n\nCall Ana back",
                                 "Short" };
    sw_textarea(ui, text[0], sizeof text[0], sw_s.h_px(100), sw_s.autofocus);
    sw_textarea(ui, text[1], sizeof text[1], sw_s.sm, sw_s.h(12));
}

/* As in an editor: numbers that scroll along, on one background. */
static void editor_draw(sw_ui *ui, void *data) {
    (void)data;
    static char text[] = "/* A sum. */\nint sum(int n)\n{\n"
                         "\tint all = 0;\n\tfor (int i = 1; i <= n; i++)\n"
                         "\t\tall += i;\n\treturn all;\n}";
    sw_div(ui, sw_s.flex_1, sw_s.overflow_y_auto, sw_s.bg.base_200) {
        sw_div(ui, sw_s.flex_row, sw_s.gap(0), sw_s.p(1)) {
            sw_label(ui, "1\n2\n3\n4\n5\n6\n7\n8", sw_s.text.muted,
                     sw_s.py_px(6));
            sw_textarea(ui, text, sizeof text, sw_s.flex_1, sw_s.ghost,
                        sw_s.field_sizing_content, sw_s.whitespace_nowrap,
                        sw_s.tab_size(4), sw_s.autofocus);
            sw_highlight(ui, 0, 12, sw_c.muted);
            sw_highlight(ui, 13, 16, sw_c.primary);
            sw_highlight(ui, 21, 24, sw_c.primary);
        }
    }
}

/* All of them, to look at. */
static void gallery_draw(sw_ui *ui, void *data) {
    static const char *const names[] = { "One", "Two", "Three" };
    (void)data;
    bool on = true, off = false;
    int one = 1;
    float x = 0.25f, y = 0.75f;

    sw_div(ui, sw_s.grid_cols(2), sw_s.gap(4)) {
        sw_div(ui) {
            sw_checkbox(ui, "On", &on, sw_s.lg);
            sw_checkbox(ui, "Off", &off);
            sw_checkbox(ui, "Disabled", &on, sw_s.disabled(true), sw_s.sm);
            sw_radio(ui, "Picked", &one, 1, sw_s.accent);
            sw_radio(ui, "Not", &one, 2);
            sw_toggle(ui, "On", &on, sw_s.success);
            sw_toggle(ui, "Off", &off, sw_s.lg);
            sw_tabs(ui, names, 3, &one);
            sw_stepper(ui, &one, -10, 10, 1, sw_s.outline);
            sw_pad(ui, &x, &y, sw_s.w_full, sw_s.h(12));
        }
        sw_div(ui) {
            sw_collapse(ui, "Open", &on);
            sw_collapse(ui, "Shut", &off, sw_s.bg.base_200);
            sw_divider(ui, "or");
            sw_divider(ui, "");
            sw_alert(ui, "Low battery", sw_s.warning);
            sw_alert(ui, "Swan could not reach the server.", sw_s.error,
                     sw_s.outline, sw_s.sm);
            sw_div(ui, sw_s.flex_row, sw_s.items.center) {
                sw_badge(ui, "9");
                sw_badge(ui, "New", sw_s.primary, sw_s.sm);
                sw_badge(ui, "Beta", sw_s.error, sw_s.lg, sw_s.outline);
            }
            sw_div(ui, sw_s.flex_row, sw_s.items.center) {
                sw_radial_progress(ui, 0, sw_s.sm);
                sw_radial_progress(ui, 70);
                sw_radial_progress(ui, 100, sw_s.success);
            }
            sw_stat(ui, "Requests", "1,204", "Up 4%", sw_s.text.primary);
        }
    }
}

/* A button in a cached div shows the mouse, though the version stays. */
static void cached_btn_draw(sw_ui *ui, void *data) {
    (void)data;
    sw_div(ui, sw_s.cache(1), sw_s.bg.base_200, sw_s.p(2)) {
        sw_btn(ui, "one");
    }
    sw_btn(ui, "two");
}

static void test_cached_btn(void) {
    sw_app app = { .draw = cached_btn_draw, .width = 144, .height = 112 };
    sw_ui ui;
    uint32_t pixels[144 * 112], fresh[144 * 112];
    struct frame_cache cache = { 0 };
    CHECK(ui_init(&ui, &app));
    ui_render_settled(&ui, pixels, 144, 112, &cache);
    int spots[][2] = { { 40, 30 }, { 40, 80 }, { 40, 30 }, { 140, 2 } };
    for (size_t i = 0; i < sizeof spots / sizeof *spots; i++) {
        move_to(&ui, spots[i][0], spots[i][1]);
        if (i == 2)
            press(&ui);
        ui_render_settled(&ui, pixels, 144, 112, &cache);
        /* Never the whole window: only what may have changed. */
        CHECK(cache.damage_count &&
              cache.damage[0].w * cache.damage[0].h < 144 * 112);
        ui_render(&ui, fresh, 144, 112);
        CHECK(!memcmp(pixels, fresh, sizeof fresh));
    }
    free(cache.nodes);
    ui_free(&ui);
}

static void test_titlebar(void) {
    CHECK(title_hit(200, 167, -16) == TITLE_DRAG);
    CHECK(title_hit(200, 168, -16) == TITLE_CLOSE);
    CHECK(title_hit(200, 199, -32) == TITLE_CLOSE);
    CHECK(title_hit(200, 199, -33) == TITLE_NONE);
    CHECK(title_hit(200, 199, 0) == TITLE_NONE);
    CHECK(title_hit(200, 200, -1) == TITLE_NONE);
    CHECK(title_hit(64, 31, -1) == TITLE_DRAG);
    CHECK(title_hit(64, 32, -1) == TITLE_CLOSE);
    CHECK(title_hit(63, 62, -1) == TITLE_DRAG);

    /* Round corners: only they change, and what is outside is clear. */
    enum { W = 40, H = 30, R = 12 };
    uint32_t pixels[W * H];
    struct canvas c = { .pixels = pixels, .width = W, .height = H };
    canvas_clear(&c, 0xff336699);
    canvas_round(&c, canvas_corners(R));
    int partly = 0;
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            uint32_t p = pixels[y * W + x];
            bool corner = (x < R || x >= W - R) && (y < R || y >= H - R);
            CHECK(corner || p == 0xff336699);
            CHECK(p == pixels[(H - 1 - y) * W + W - 1 - x]);
            partly += p >> 24 && p >> 24 < 255;
        }
    CHECK(!pixels[0] && !pixels[W * H - 1] && partly > 8);
}

int main(int argc, char **argv) {
    if (argc != 3) {
        fprintf(stderr, "usage: %s GOLDEN_DIR OUT_DIR\n", argv[0]);
        return 2;
    }
    unsetenv("SWAN_THEME");
    setenv("HOME", "/nonexistent", 1); /* nor the desktop's theme */
    unsetenv("XDG_STATE_HOME");

    test_styles();
    test_titlebar();
    test_scroll();
    test_nested_scroll();
    test_scroll_into_view();
    test_pointer();
    test_absolute();
    test_layers();
    test_limits();
    test_hover();
    test_window_style();
    test_held();
    test_holes();
    test_clicks();
    test_sized_space();
    test_reorder();
    test_made();
    test_kept();
    test_kept_spaces();
    test_state_section();
    test_state_places();
    test_state_items();
    test_state_space();
    test_state_identity();
    test_controls();
    test_pad();
    test_shapes();
    test_far_shapes();
    test_paths();
    test_cached_btn();
    test_custom();
    test_disabled();
    test_identity();
    test_fields();
    test_debounce();
    test_typing();
    test_field_styles();
    test_textarea();
    test_undo();
    test_code();
    test_autofocus();
    test_hidden_fields();
    test_cache();
    test_mixed_cache();
    test_changes();
    test_fixed();
    test_natural_size();
    test_grow();
    test_justify();
    test_centred_clock();
    test_flex_minimum();
    test_width_limits();
    test_grid();
    test_grid_spans();
    test_height_limits();
    test_lines();
    test_scroll_shrinks();
    test_many_views();
    test_truncate();
    test_wrap();
    test_wrap_scroll();
    test_bundles();
    test_misuse();
    test_window_sizes();
    test_room();
    test_baseline();
    test_wrap_limits();
    test_invisible();
    test_fit();
    test_title();
    test_clear();
    const char *slash = strrchr(argv[0], '/');
    test_default_draw(slash ? slash + 1 : argv[0]);
    test_theme_switch();
    test_next_theme();
    test_theme_contrast();

    struct monitor m = {
        .cpu = 37,
        .mem = 91,
        .cpu_text = "37%",
        .mem_text = "14.6 / 16.0 GB",
    };
    for (int i = 0; i < 60; i++) {
        m.history[i] = 30 + 25 * sinf((float)i / 5) + (float)(i % 7) * 3;
    }
    sw_app monitor = { .draw = monitor_draw, .state = &m };
    render(&monitor, 420, 260, 120, "monitor", argv[1], argv[2]);
    render(&monitor, 420, 260, 180, "monitor-1.5x", argv[1], argv[2]);
    monitor.theme = "light";
    render(&monitor, 420, 260, 120, "monitor-light", argv[1], argv[2]);

    sw_app align = { .draw = align_draw };
    render(&align, 200, 190, 120, "text-align", argv[1], argv[2]);

    sw_app corners = { .draw = rounded_draw };
    render(&corners, 260, 176, 120, "rounded-sides", argv[1], argv[2]);
    render(&corners, 260, 176, 180, "rounded-sides-1.5x", argv[1], argv[2]);

    sw_app dotted_graph = { .draw = dotted_graph_draw };
    render(&dotted_graph, 144, 96, 180, "dotted-graph", argv[1], argv[2]);
    sw_app icons = { .draw = icons_draw };
    render(&icons, 360, 260, 180, "icons", argv[1], argv[2]);
    sw_app textarea = { .draw = textarea_draw };
    render(&textarea, 220, 180, 180, "textarea", argv[1], argv[2]);
    sw_app editor = { .draw = editor_draw };
    render(&editor, 220, 150, 180, "editor", argv[1], argv[2]);
    sw_app gallery = { .draw = gallery_draw };
    render(&gallery, 440, 400, 180, "components", argv[1], argv[2]);
    sw_app waveform = { .draw = waveform_draw };
    render(&waveform, 300, 300, 120, "waveform", argv[1], argv[2]);

    const char *theme;
    for (int i = 0; (theme = sw_theme_at(i)); i++) {
        char name[64];
        sw_app app = { .draw = widgets_draw, .theme = theme };
        snprintf(name, sizeof name, "widgets-%s", theme);
        render(&app, 460, 180, 120, name, argv[1], argv[2]);
    }

    if (failures) {
        fprintf(stderr, "ui-test: %d failure(s)\n", failures);
        return 1;
    }
    printf("ui-test: ok\n");
    return 0;
}
