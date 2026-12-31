/* Paths in SVG's notation: lines along one, for sw_path, and the lines that
 * one is made of, for svg.c. In a file of its own, and reached only through
 * sw_path and sw_img, so an app without either doesn't link it. */
#include "path.h"
#include "canvas.h"
#include <math.h>
#include <stdlib.h>

static struct path_point in_pixels(const struct path_pen *pen,
                                   struct path_point p) {
    return (struct path_point){ pen->x + p.x * pen->scale,
                                pen->y + p.y * pen->scale };
}

void path_line(struct path_pen *pen, struct path_point to) {
    if (pen->count == pen->capacity) {
        int capacity = pen->capacity ? 2 * pen->capacity : 64;
        if (pen->most && capacity > pen->most)
            return;
        void *more =
            realloc(pen->segments, (size_t)capacity * sizeof *pen->segments);
        if (!more)
            return;
        pen->segments = more;
        pen->capacity = capacity;
    }
    pen->segments[pen->count++] =
        (struct path_segment){ in_pixels(pen, pen->at), in_pixels(pen, to),
                               !pen->drawing, false };
    pen->drawing = true;
    pen->at = to;
}

SMALL void path_move(struct path_pen *pen, struct path_point to) {
    pen->at = to;
    pen->drawing = false;
}

SMALL void path_close(struct path_pen *pen, struct path_point start) {
    path_line(pen, start);
    if (pen->count)
        pen->segments[pen->count - 1].closes = true;
    pen->drawing = false;
}

/* How many lines look like a curve that strays this many pixels from one. */
static int steps(float stray) {
    const float close = 0.1f;
    float n = ceilf(sqrtf(stray / close));
    return n >= 1 ? (int)fminf(n, 100) : 1; /* and 1 for a NaN */
}

SMALL static void curve_to(struct path_pen *pen, struct path_point b,
                           struct path_point c, struct path_point d) {
    struct path_point a = pen->at;
    float one = hypotf(a.x - 2 * b.x + c.x, a.y - 2 * b.y + c.y);
    float two = hypotf(b.x - 2 * c.x + d.x, b.y - 2 * c.y + d.y);
    int n = steps(0.75f * fmaxf(one, two) * pen->scale);
    for (int i = 1; i <= n; i++) {
        float t = (float)i / (float)n, s = 1 - t;
        float ka = s * s * s, kb = 3 * s * s * t, kc = 3 * s * t * t,
              kd = t * t * t;
        path_line(pen, (struct path_point){
                           ka * a.x + kb * b.x + kc * c.x + kd * d.x,
                           ka * a.y + kb * b.y + kc * c.y + kd * d.y });
    }
}

/* From SVG's two ends and flags to a centre and angles, as in appendix B.2.4
 * of the SVG 2 specification. */
SMALL void path_arc(struct path_pen *pen, float rx, float ry, float degrees,
                    bool large, bool sweep, struct path_point to) {
    const float pi = 3.14159265f;
    struct path_point from = pen->at;
    float turn = degrees * pi / 180, c = cosf(turn), s = sinf(turn);
    float dx = (from.x - to.x) / 2, dy = (from.y - to.y) / 2;
    float x = c * dx + s * dy, y = c * dy - s * dx;

    rx = fabsf(rx);
    ry = fabsf(ry);
    if (!(rx > 0) || !(ry > 0) || (dx == 0 && dy == 0)) {
        path_line(pen, to);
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
        path_line(pen, (struct path_point){ mx + c * px - s * py,
                                            my + s * px + c * py });
    }
    path_line(pen, to);
}

static const char *skip(const char *p) {
    while (*p == ' ' || *p == ',' || (*p >= '\t' && *p <= '\r'))
        p++;
    return p;
}

/* Not strtof, which follows the locale. */
SMALL bool path_number(const char **text, float *value) {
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
    /* 1e-5, but the e in 1em is the start of a unit. */
    if (digits && (*p == 'e' || *p == 'E')) {
        const char *e = p + 1;
        bool small = *e == '-';
        int power = 0;
        if (*e == '-' || *e == '+')
            e++;
        if (*e >= '0' && *e <= '9') {
            for (; *e >= '0' && *e <= '9'; e++)
                power = power < 100 ? power * 10 + (*e - '0') : power;
            n *= powf(10, (float)(small ? -power : power));
            p = e;
        }
    }
    *text = p;
    *value = sign * n;
    return digits && isfinite(n);
}

/* An arc's two flags may have nothing between them: a1 1 0 011 1. */
SMALL static bool flag(const char **text, float *value) {
    const char *p = skip(*text);
    *value = *p == '1';
    *text = p + 1;
    return *p == '0' || *p == '1';
}

SMALL bool path_follow(struct path_pen *pen, const char *path) {
    struct path_point start = { 0 }, handle = { 0 };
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
        struct path_point from = relative ? pen->at : (struct path_point){ 0 };
        float n[7];
        int count = kind == 'z'                  ? 0
                    : kind == 'h' || kind == 'v' ? 1
                    : kind == 'c'                ? 6
                    : kind == 's' || kind == 'q' ? 4
                    : kind == 'a'                ? 7
                                                 : 2;
        for (int i = 0; i < count; i++) {
            bool ok = kind == 'a' && (i == 3 || i == 4)
                          ? flag(&path, &n[i])
                          : path_number(&path, &n[i]);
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
        struct path_point a = pen->at;
        /* s and t start as a mirror of how the last curve ended. */
        struct path_point mirror = { 2 * a.x - handle.x, 2 * a.y - handle.y };
        switch (kind) {
        case 'm':
            start = (struct path_point){ n[0], n[1] };
            path_move(pen, start);
            break;
        case 'l':
            path_line(pen, (struct path_point){ n[0], n[1] });
            break;
        case 'h':
            path_line(pen, (struct path_point){ n[0] + from.x, a.y });
            break;
        case 'v':
            path_line(pen, (struct path_point){ a.x, n[0] + from.y });
            break;
        case 'z':
            path_close(pen, start);
            break;
        case 'c':
            handle = (struct path_point){ n[2], n[3] };
            curve_to(pen, (struct path_point){ n[0], n[1] }, handle,
                     (struct path_point){ n[4], n[5] });
            break;
        case 's':
            if (last != 'c' && last != 's')
                mirror = a;
            handle = (struct path_point){ n[0], n[1] };
            curve_to(pen, mirror, handle, (struct path_point){ n[2], n[3] });
            break;
        case 'q':
        case 't': {
            struct path_point to = { n[count - 2], n[count - 1] };
            handle = kind == 'q' ? (struct path_point){ n[0], n[1] }
                     : last == 'q' || last == 't' ? mirror
                                                  : a;
            struct path_point b = { a.x + (handle.x - a.x) * 2 / 3,
                                    a.y + (handle.y - a.y) * 2 / 3 };
            struct path_point c = { to.x + (handle.x - to.x) * 2 / 3,
                                    to.y + (handle.y - to.y) * 2 / 3 };
            curve_to(pen, b, c, to);
            break;
        }
        case 'a':
            path_arc(pen, n[0], n[1], n[2], n[3] != 0, n[4] != 0,
                     (struct path_point){ n[5] + from.x, n[6] + from.y });
            break;
        default:
            return false;
        }
        last = kind;
    }
    return true;
}

/* How far the middle of a pixel is from a line, or just reach if it is further
 * than that, as most are. */
static float distance(const struct path_segment *s, float x, float y,
                      float reach) {
    float dx = s->b.x - s->a.x, dy = s->b.y - s->a.y;
    float length2 = dx * dx + dy * dy;
    x -= s->a.x;
    y -= s->a.y;
    float t = length2 > 0 ? (x * dx + y * dy) / length2 : 0;
    t = t > 0 ? t < 1 ? t : 1 : 0;
    x -= t * dx;
    y -= t * dy;
    return x * x + y * y > reach * reach ? reach : hypotf(x, y);
}

bool path_draw(struct canvas *canvas, const char *path, float x, float y,
               float scale, float thickness, uint32_t argb) {
    enum { TILE = 64 };
    struct path_pen pen = { .x = x, .y = y, .scale = scale };
    bool ok = path_follow(&pen, path);
    float half = thickness / 2, reach = half + 1;
    float left = 1e9f, top = 1e9f, right = -1e9f, bottom = -1e9f;

    for (int i = 0; i < pen.count; i++) {
        const struct path_segment *s = &pen.segments[i];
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
                const struct path_segment *s = &pen.segments[i];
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
                    float in = half + 0.5f -
                               distance(s, (float)px + 0.5f, middle, reach);
                    if (in > cover[px - tile])
                        cover[px - tile] = in;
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
