/* sw_path: lines along a path in SVG's notation. In a file of its own, and
 * reached only through sw_path, so an app without one doesn't link it. */
#include "path.h"
#include "canvas.h"
#include <math.h>
#include <stdlib.h>

struct point {
    float x, y;
};
struct segment {
    struct point a, b;
};
struct pen {
    struct segment *segments;
    int count, capacity;
    struct point at;
    float scale, x, y; /* from the path's grid to pixels */
};

static struct point in_pixels(const struct pen *pen, struct point p) {
    return (struct point){ pen->x + p.x * pen->scale,
                           pen->y + p.y * pen->scale };
}

static void line_to(struct pen *pen, struct point to) {
    if (pen->count == pen->capacity) {
        int capacity = pen->capacity ? 2 * pen->capacity : 64;
        void *more =
            realloc(pen->segments, (size_t)capacity * sizeof *pen->segments);
        if (!more)
            return;
        pen->segments = more;
        pen->capacity = capacity;
    }
    pen->segments[pen->count++] =
        (struct segment){ in_pixels(pen, pen->at), in_pixels(pen, to) };
    pen->at = to;
}

/* How many lines look like a curve that strays this many pixels from one. */
static int steps(float stray) {
    const float close = 0.1f;
    float n = ceilf(sqrtf(stray / close));
    return n >= 1 ? (int)fminf(n, 100) : 1; /* and 1 for a NaN */
}

static void curve_to(struct pen *pen, struct point b, struct point c,
                     struct point d) {
    struct point a = pen->at;
    float one = hypotf(a.x - 2 * b.x + c.x, a.y - 2 * b.y + c.y);
    float two = hypotf(b.x - 2 * c.x + d.x, b.y - 2 * c.y + d.y);
    int n = steps(0.75f * fmaxf(one, two) * pen->scale);
    for (int i = 1; i <= n; i++) {
        float t = (float)i / (float)n, s = 1 - t;
        float ka = s * s * s, kb = 3 * s * s * t, kc = 3 * s * t * t,
              kd = t * t * t;
        line_to(pen,
                (struct point){ ka * a.x + kb * b.x + kc * c.x + kd * d.x,
                                ka * a.y + kb * b.y + kc * c.y + kd * d.y });
    }
}

/* From SVG's two ends and flags to a centre and angles, as in appendix B.2.4
 * of the SVG 2 specification. */
static void arc_to(struct pen *pen, float rx, float ry, float degrees,
                   bool large, bool sweep, struct point to) {
    const float pi = 3.14159265f;
    struct point from = pen->at;
    float turn = degrees * pi / 180, c = cosf(turn), s = sinf(turn);
    float dx = (from.x - to.x) / 2, dy = (from.y - to.y) / 2;
    float x = c * dx + s * dy, y = c * dy - s * dx;

    rx = fabsf(rx);
    ry = fabsf(ry);
    if (!(rx > 0) || !(ry > 0) || (dx == 0 && dy == 0)) {
        line_to(pen, to);
        return;
    }
    /* Too small to reach both ends: just big enough. */
    float reach = x * x / (rx * rx) + y * y / (ry * ry);
    if (reach > 1) {
        rx *= sqrtf(reach);
        ry *= sqrtf(reach);
        reach = 1;
    }
    float k = sqrtf((1 - reach) / reach) * (large == sweep ? -1 : 1);
    float cx = k * rx * y / ry, cy = -k * ry * x / rx;
    float start = atan2f((y - cy) / ry, (x - cx) / rx);
    float swept = atan2f((-y - cy) / ry, (-x - cx) / rx) - start;
    if (sweep && swept < 0)
        swept += 2 * pi;
    else if (!sweep && swept > 0)
        swept -= 2 * pi;
    float mx = c * cx - s * cy + (from.x + to.x) / 2;
    float my = s * cx + c * cy + (from.y + to.y) / 2;
    int n = steps(fmaxf(rx, ry) * pen->scale * swept * swept / 8);
    for (int i = 1; i < n; i++) {
        float at = start + swept * (float)i / (float)n;
        float px = rx * cosf(at), py = ry * sinf(at);
        line_to(pen,
                (struct point){ mx + c * px - s * py, my + s * px + c * py });
    }
    line_to(pen, to);
}

static const char *skip(const char *p) {
    while (*p == ' ' || *p == ',' || *p == '\n' || *p == '\t')
        p++;
    return p;
}

/* Not strtof, which follows the locale. */
static bool number(const char **text, float *value) {
    const char *p = skip(*text);
    float sign = 1, n = 0, unit = 1;
    bool digits = false;
    if (*p == '-' || *p == '+')
        sign = *p++ == '-' ? -1 : 1;
    for (; *p >= '0' && *p <= '9'; p++, digits = true)
        n = n * 10 + (float)(*p - '0');
    if (*p == '.') {
        for (p++; *p >= '0' && *p <= '9'; p++, digits = true)
            n += (float)(*p - '0') * (unit /= 10);
    }
    *text = p;
    *value = sign * n;
    return digits && isfinite(n);
}

/* An arc's two flags may have nothing between them: a1 1 0 011 1. */
static bool flag(const char **text, float *value) {
    const char *p = skip(*text);
    *value = *p == '1';
    *text = p + 1;
    return *p == '0' || *p == '1';
}

static bool follow(struct pen *pen, const char *path) {
    struct point start = { 0 }, handle = { 0 };
    char command = 0, last = 0;

    for (path = skip(path); *path; path = skip(path)) {
        if ((*path >= 'a' && *path <= 'z') || (*path >= 'A' && *path <= 'Z'))
            command = *path++;
        else if (command == 'M' || command == 'm')
            command = command == 'M' ? 'L' : 'l';
        else if (!command || command == 'z' || command == 'Z')
            return false;
        bool relative = command >= 'a';
        char kind = (char)(relative ? command : command + 'a' - 'A');
        struct point from = relative ? pen->at : (struct point){ 0 };
        float n[7];
        int count = kind == 'z'                  ? 0
                    : kind == 'h' || kind == 'v' ? 1
                    : kind == 'c'                ? 6
                    : kind == 's' || kind == 'q' ? 4
                    : kind == 'a'                ? 7
                                                 : 2;
        for (int i = 0; i < count; i++) {
            bool ok = kind == 'a' && (i == 3 || i == 4) ? flag(&path, &n[i])
                                                        : number(&path, &n[i]);
            if (!ok)
                return false;
        }
        /* Points come in pairs; an arc's is the last one. */
        if (kind != 'a' && kind != 'h' && kind != 'v') {
            for (int i = 0; i < count; i += 2) {
                n[i] += from.x;
                n[i + 1] += from.y;
            }
        }
        struct point a = pen->at;
        /* s and t start as a mirror of how the last curve ended. */
        struct point mirror = { 2 * a.x - handle.x, 2 * a.y - handle.y };
        switch (kind) {
        case 'm':
            pen->at = start = (struct point){ n[0], n[1] };
            break;
        case 'l':
            line_to(pen, (struct point){ n[0], n[1] });
            break;
        case 'h':
            line_to(pen, (struct point){ n[0] + from.x, a.y });
            break;
        case 'v':
            line_to(pen, (struct point){ a.x, n[0] + from.y });
            break;
        case 'z':
            line_to(pen, start);
            break;
        case 'c':
            handle = (struct point){ n[2], n[3] };
            curve_to(pen, (struct point){ n[0], n[1] }, handle,
                     (struct point){ n[4], n[5] });
            break;
        case 's':
            if (last != 'c' && last != 's')
                mirror = a;
            handle = (struct point){ n[0], n[1] };
            curve_to(pen, mirror, handle, (struct point){ n[2], n[3] });
            break;
        case 'q':
        case 't': {
            struct point to = { n[count - 2], n[count - 1] };
            handle = kind == 'q'                  ? (struct point){ n[0], n[1] }
                     : last == 'q' || last == 't' ? mirror
                                                  : a;
            struct point b = { a.x + (handle.x - a.x) * 2 / 3,
                               a.y + (handle.y - a.y) * 2 / 3 };
            struct point c = { to.x + (handle.x - to.x) * 2 / 3,
                               to.y + (handle.y - to.y) * 2 / 3 };
            curve_to(pen, b, c, to);
            break;
        }
        case 'a':
            arc_to(pen, n[0], n[1], n[2], n[3] != 0, n[4] != 0,
                   (struct point){ n[5] + from.x, n[6] + from.y });
            break;
        default:
            return false;
        }
        last = kind;
    }
    return true;
}

/* How far the middle of a pixel is from a line. */
static float distance(const struct segment *s, float x, float y) {
    float dx = s->b.x - s->a.x, dy = s->b.y - s->a.y;
    float length2 = dx * dx + dy * dy;
    x -= s->a.x;
    y -= s->a.y;
    float t = length2 > 0 ? (x * dx + y * dy) / length2 : 0;
    t = fminf(fmaxf(t, 0), 1);
    return hypotf(x - t * dx, y - t * dy);
}

bool path_draw(struct canvas *canvas, const char *path, float x, float y,
               float scale, float thickness, uint32_t argb) {
    enum { TILE = 64 };
    struct pen pen = { .x = x, .y = y, .scale = scale };
    bool ok = follow(&pen, path);
    float half = thickness / 2, reach = half + 1;
    float left = 1e9f, top = 1e9f, right = -1e9f, bottom = -1e9f;

    for (int i = 0; i < pen.count; i++) {
        const struct segment *s = &pen.segments[i];
        left = fminf(left, fminf(s->a.x, s->b.x));
        right = fmaxf(right, fmaxf(s->a.x, s->b.x));
        top = fminf(top, fminf(s->a.y, s->b.y));
        bottom = fmaxf(bottom, fmaxf(s->a.y, s->b.y));
    }
    /* Kept near the canvas, as a float past an int's range can't be one. */
    float w = (float)canvas->width, h = (float)canvas->height;
    int x0 = (int)fminf(fmaxf(floorf(left - reach), 0), w);
    int y0 = (int)fminf(fmaxf(floorf(top - reach), 0), h);
    int x1 = (int)fmaxf(fminf(ceilf(right + reach), w), (float)x0);
    int y1 = (int)fmaxf(fminf(ceilf(bottom + reach), h), (float)y0);
    struct rect r =
        canvas_bounds(canvas, (struct rect){ x0, y0, x1 - x0, y1 - y0 });
    x0 = r.x;
    y0 = r.y;
    x1 = r.x + r.w;
    y1 = r.y + r.h;

    /* Each pixel is painted once, by its nearest line, so that a clear
     * colour isn't darker where lines meet. */
    for (int row = y0; ok && row < y1; row++) {
        for (int tile = x0; tile < x1; tile += TILE) {
            float cover[TILE] = { 0 };
            int end = tile + TILE < x1 ? tile + TILE : x1;
            for (int i = 0; i < pen.count; i++) {
                const struct segment *s = &pen.segments[i];
                float middle = (float)row + 0.5f;
                if (fminf(s->a.y, s->b.y) - reach > middle ||
                    fmaxf(s->a.y, s->b.y) + reach < middle)
                    continue;
                float low = fminf(s->a.x, s->b.x) - reach;
                float high = fmaxf(s->a.x, s->b.x) + reach;
                if (low >= (float)end || high < (float)tile)
                    continue;
                int from = low > (float)tile ? (int)low : tile;
                int to = high < (float)end ? (int)high + 1 : end;
                for (int px = from; px < to && px < end; px++) {
                    float d = distance(s, (float)px + 0.5f, middle);
                    cover[px - tile] = fmaxf(cover[px - tile], half + 0.5f - d);
                }
            }
            for (int px = tile; px < end; px++) {
                if (cover[px - tile] > 0)
                    canvas_blend(canvas, px, row, argb,
                                 fminf(cover[px - tile], 1));
            }
        }
    }
    free(pen.segments);
    return ok;
}
