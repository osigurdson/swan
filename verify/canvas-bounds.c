/* make verify-canvas: what canvas_bounds can return, and that canvas_rect gives
 * it what it needs. CBMC takes each nondet_ value as every one it could be.
 * verify/run.py has the checks that start at each function here. */
#include "canvas.h"
#include <limits.h>
#include <math.h>

struct canvas nondet_canvas(void);
struct rect nondet_rect(void);
float nondet_float(void);
int64_t nondet_int64(void);

/* Well past any int, so that at + size can't overflow either. */
#define FAR_OUT (INT64_C(1) << 40)

/* What canvas.h asks for: x + w and y + h fit in an int. */
static bool ends_fit(struct rect r) {
    int64_t right = (int64_t)r.x + r.w, bottom = (int64_t)r.y + r.h;
    return right >= INT_MIN && right <= INT_MAX && bottom >= INT_MIN &&
           bottom <= INT_MAX;
}

static bool contract(const struct canvas *canvas, struct rect r) {
    return ends_fit(r) && (!canvas->limited || ends_fit(canvas->limit)) &&
           (!canvas->clipped || ends_fit(canvas->clip));
}

/* Is at one of the size pixels after from? None are, if size is below 0. */
static bool within(int64_t at, int64_t from, int64_t size) {
    return from <= at && at < from + size;
}

/* Every canvas and rectangle that the contract allows, and any column. Each
 * axis is a set of whole numbers by itself, also where the other one is empty.
 */
void check_columns(void) {
    struct canvas canvas = nondet_canvas();
    struct rect r = nondet_rect(), limit = canvas.limit, clip = canvas.clip;
    int64_t at = nondet_int64();
    __CPROVER_assume(contract(&canvas, r));
    __CPROVER_assume(at >= -FAR_OUT && at <= FAR_OUT);

    struct rect got = canvas_bounds(&canvas, r);

    bool want = within(at, 0, canvas.width) && within(at, r.x, r.w) &&
                (!canvas.limited || within(at, limit.x, limit.w)) &&
                (!canvas.clipped || within(at, clip.x, clip.w));
    int64_t right = (int64_t)got.x + got.w;
    __CPROVER_assert(got.w >= 0, "the width is not below 0");
    __CPROVER_assert(right <= INT_MAX, "the right edge fits in an int");
    __CPROVER_assert(!got.w || (got.x >= 0 && right <= canvas.width),
                     "what there is, is on the canvas");
    __CPROVER_assert(!want || within(at, got.x, got.w), "no column is lost");
    __CPROVER_assert(want || !within(at, got.x, got.w), "no column is added");
}

/* The same for rows. */
void check_rows(void) {
    struct canvas canvas = nondet_canvas();
    struct rect r = nondet_rect(), limit = canvas.limit, clip = canvas.clip;
    int64_t at = nondet_int64();
    __CPROVER_assume(contract(&canvas, r));
    __CPROVER_assume(at >= -FAR_OUT && at <= FAR_OUT);

    struct rect got = canvas_bounds(&canvas, r);

    bool want = within(at, 0, canvas.height) && within(at, r.y, r.h) &&
                (!canvas.limited || within(at, limit.y, limit.h)) &&
                (!canvas.clipped || within(at, clip.y, clip.h));
    int64_t bottom = (int64_t)got.y + got.h;
    __CPROVER_assert(got.h >= 0, "the height is not below 0");
    __CPROVER_assert(bottom <= INT_MAX, "the bottom edge fits in an int");
    __CPROVER_assert(!got.h || (got.y >= 0 && bottom <= canvas.height),
                     "what there is, is on the canvas");
    __CPROVER_assert(!want || within(at, got.y, got.h), "no row is lost");
    __CPROVER_assert(want || !within(at, got.y, got.h), "no row is added");
}

/* Without the contract. This has to fail, or the contract asks too much. */
void probe_bounds(void) {
    struct canvas canvas = nondet_canvas();
    struct rect r = nondet_rect();
    canvas_bounds(&canvas, r);
}

/* What check_bounds covers is really there: the contract rules none of it out.
 */
void reach_bounds(void) {
    struct canvas canvas = nondet_canvas();
    struct rect r = nondet_rect(), limit = canvas.limit, clip = canvas.clip;
    bool limited = canvas.limited, clipped = canvas.clipped;
    __CPROVER_assume(contract(&canvas, r));

    struct rect got = canvas_bounds(&canvas, r);

    bool some = got.w > 0 && got.h > 0;
    bool sizes = r.w > 0 && r.h > 0 && canvas.width > 0 && canvas.height > 0;
    __CPROVER_cover(some && !limited && !clipped);
    __CPROVER_cover(some && limited && !clipped);
    __CPROVER_cover(some && !limited && clipped);
    __CPROVER_cover(some && limited && clipped);
    /* Cut off on every side: by the canvas, by the limit and by the clip. */
    __CPROVER_cover(some && r.x < 0 && r.y < 0 && got.w == canvas.width &&
                    got.h == canvas.height && r.x + r.w > canvas.width &&
                    r.y + r.h > canvas.height);
    __CPROVER_cover(some && limited && r.x < limit.x && got.x == limit.x &&
                    got.w == limit.w && r.x + r.w > limit.x + limit.w);
    __CPROVER_cover(some && clipped && r.y < clip.y && got.y == clip.y &&
                    got.h == clip.h && r.y + r.h > clip.y + clip.h);
    /* Apart, and touching, which is apart too. */
    __CPROVER_cover(sizes && !got.w && r.x > canvas.width);
    __CPROVER_cover(sizes && !got.w && r.x == canvas.width);
    __CPROVER_cover(sizes && !got.w && r.x + r.w == 0);
    __CPROVER_cover(sizes && limited && limit.w > 0 && limit.x > 0 && !got.w &&
                    r.x + r.w == limit.x);
    __CPROVER_cover(sizes && clipped && clip.h > 0 && clip.y > 0 && !got.h &&
                    r.y + r.h == clip.y);
    /* One axis is empty, and the other isn't. */
    __CPROVER_cover(!got.w && got.h > 0);
    __CPROVER_cover(got.w > 0 && !got.h);
    /* As far as an int goes, and sizes below 0. The widest r from INT_MIN ends
     * before 0, so the first that shows starts at INT_MIN + 2. */
    __CPROVER_cover(sizes && !got.w && r.x == INT_MIN && r.w == INT_MAX);
    __CPROVER_cover(some && r.x == INT_MIN + 2);
    __CPROVER_cover(some && r.x + r.w == INT_MAX && canvas.width == INT_MAX &&
                    got.x + got.w == INT_MAX);
    __CPROVER_cover(some && got.w == INT_MAX);
    __CPROVER_cover(r.w < 0 && r.h < 0);
    /* What isn't in use can be anything. */
    __CPROVER_cover(some && !limited && !ends_fit(limit));
    __CPROVER_cover(some && !clipped && !ends_fit(clip));
}

/* Any float at all, infinite ones and NaN included. */
void check_rect(void) {
    float left = nondet_float(), top = nondet_float();
    float right = nondet_float(), bottom = nondet_float();
    const float far = (float)CANVAS_FAR;

    struct rect got = canvas_rect(left, top, right, bottom);

    __CPROVER_assert(ends_fit(got), "it is what canvas_bounds needs");
    __CPROVER_assert(got.x >= -CANVAS_FAR && got.x <= CANVAS_FAR &&
                         got.y >= -CANVAS_FAR && got.y <= CANVAS_FAR,
                     "it starts within CANVAS_FAR");
    __CPROVER_assert(
        got.x + got.w >= -CANVAS_FAR && got.x + got.w <= CANVAS_FAR &&
            got.y + got.h >= -CANVAS_FAR && got.y + got.h <= CANVAS_FAR,
        "it ends within CANVAS_FAR");
    __CPROVER_assert(!(left <= right) || got.w >= 0, "edges stay in order");
    __CPROVER_assert(!(fabsf(left) <= far) || fabs((double)got.x - left) <= 1,
                     "an edge that isn't too far moves by a pixel at most");
}

void reach_rect(void) {
    float left = nondet_float(), right = nondet_float();
    struct rect got = canvas_rect(left, 0, right, 1);

    __CPROVER_cover(isnan(left) && isnan(right));
    __CPROVER_cover(isinf(left) && isinf(right) && got.w > 0);
    __CPROVER_cover(left < -3e9f && right > 3e9f && got.w == 2 * CANVAS_FAR);
    __CPROVER_cover(left == 2.5f && got.x == 3);
    __CPROVER_cover(left == -2.5f && got.x == -3);
}
