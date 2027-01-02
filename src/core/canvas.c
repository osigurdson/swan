#include "canvas.h"
#include <math.h>
#include <stddef.h>
#include <string.h>

/* All four channels * by / 255, rounded. Two channels at a time, without a
 * branch, so that a see-through fill is vectorized. For every v here, v / 255
 * is (v + 1 + (v >> 8)) >> 8. */
static uint32_t scale_channels(uint32_t argb, uint32_t by) {
    const uint32_t two = 0xff00ff;
    uint32_t rb = (argb & two) * by + 0x7f007f;
    uint32_t ag = (argb >> 8 & two) * by + 0x7f007f;

    rb = (rb + 0x10001 + (rb >> 8 & two)) >> 8 & two;
    ag = (ag + 0x10001 + (ag >> 8 & two)) & ~two;
    return rb | ag;
}

static uint32_t premultiply(uint32_t argb, unsigned coverage) {
    unsigned a = ((argb >> 24) * coverage + 127) / 255;

    return scale_channels(argb | 0xff000000, a);
}

/* Source-over: src is premultiplied. */
static uint32_t over(uint32_t src, uint32_t dst) {
    return src + scale_channels(dst, 255 - (src >> 24));
}

/* Premultiplied, so all four channels fade alike. */
static uint32_t fade(uint32_t argb, float keep) {
    uint32_t out = 0;

    for (int shift = 0; shift < 32; shift += 8)
        out |= (uint32_t)((float)((argb >> shift) & 0xff) * keep + 0.5f)
               << shift;
    return out;
}

static int nearest_pixel(float v) {
    v = fminf(fmaxf(v, -(float)CANVAS_FAR), (float)CANVAS_FAR);
    return v >= 0 ? (int)(v + 0.5f) : -(int)(-v + 0.5f);
}

struct rect canvas_rect(float left, float top, float right, float bottom) {
    int x0 = nearest_pixel(left), y0 = nearest_pixel(top);

    return (struct rect){ x0, y0, nearest_pixel(right) - x0,
                          nearest_pixel(bottom) - y0 };
}

struct rect canvas_bounds(const struct canvas *canvas, struct rect r) {
    int x0 = r.x < 0 ? 0 : r.x;
    int y0 = r.y < 0 ? 0 : r.y;
    int x1 = r.x + r.w > canvas->width ? canvas->width : r.x + r.w;
    int y1 = r.y + r.h > canvas->height ? canvas->height : r.y + r.h;

    if (canvas->limited) {
        struct rect c = canvas->limit;
        x0 = x0 > c.x ? x0 : c.x;
        y0 = y0 > c.y ? y0 : c.y;
        x1 = x1 < c.x + c.w ? x1 : c.x + c.w;
        y1 = y1 < c.y + c.h ? y1 : c.y + c.h;
    }
    if (canvas->clipped) {
        struct rect c = canvas->clip;
        x0 = x0 > c.x ? x0 : c.x;
        y0 = y0 > c.y ? y0 : c.y;
        x1 = x1 < c.x + c.w ? x1 : c.x + c.w;
        y1 = y1 < c.y + c.h ? y1 : c.y + c.h;
    }

    return (struct rect){ x0, y0, x1 > x0 ? x1 - x0 : 0,
                          y1 > y0 ? y1 - y0 : 0 };
}

struct corners canvas_corners(float radius) {
    return (struct corners){ { radius, radius, radius, radius } };
}

bool canvas_rounded(struct corners c) {
    return c.at[0] > 0 || c.at[1] > 0 || c.at[2] > 0 || c.at[3] > 0;
}

/* The room for a corner on a side that it shares with another. */
static float share_side(float length, float other) {
    float half = length / 2;
    return other < half ? length - fmaxf(other, 0) : half;
}

struct corners canvas_fit(struct rect r, struct corners c) {
    struct corners fit;

    for (int i = 0; i < 4; i++) {
        /* Across from it, and below or above it. */
        float room_w = share_side((float)r.w, c.at[i ^ 1]);
        float room_h = share_side((float)r.h, c.at[3 - i]);
        fit.at[i] = fmaxf(0, fminf(c.at[i], fminf(room_w, room_h)));
    }
    return fit;
}

/* How much of pixel (x, y) is inside r with corners that fit, from 0 to 1,
 * using the distance from the pixel centre to the curve. */
static float rounded_coverage(struct rect r, struct corners c, int x, int y) {
    float half_w = r.w / 2.0f, half_h = r.h / 2.0f;
    float from_x = x + 0.5f - (r.x + half_w);
    float from_y = y + 0.5f - (r.y + half_h);
    float least = 1;

    for (int i = 0; i < 4; i++) {
        bool right = i == TOP_RIGHT || i == BOTTOM_RIGHT;
        bool bottom = i == BOTTOM_RIGHT || i == BOTTOM_LEFT;
        float radius = c.at[i];
        float ox = (right ? from_x : -from_x) - (half_w - radius);
        float oy = (bottom ? from_y : -from_y) - (half_h - radius);

        /* Only past its centre both ways does it cut anything off. */
        if (ox > 0 && oy > 0) {
            float d = sqrtf(ox * ox + oy * oy) - radius;
            least = fminf(least, 0.5f - d);
        }
    }
    return least <= 0 ? 0 : least;
}

/* How many pixels at the end of a row a corner may cut into, for a row whose
 * middle is this far from the corner's side. */
static int corner_cut(float radius, float from_side) {
    float down = radius - from_side, whole = radius - 0.5f;

    if (down <= 0)
        return 0;
    /* Where the curve covers whole pixels, and one more for rounding. */
    float across = whole > down ? sqrtf(whole * whole - down * down) : 0;
    return (int)ceilf(fminf(radius, whole - across + 1));
}

/* The pixels from *left to *right of row y of r are inside whatever its
 * corners are; those beside them may be partly covered. */
static void whole_run(struct rect r, struct corners c, int y, int *left,
                      int *right) {
    float top = (float)(y - r.y) + 0.5f, bottom = (float)r.h - top;
    int before = corner_cut(c.at[TOP_LEFT], top);
    int below = corner_cut(c.at[BOTTOM_LEFT], bottom);
    int after = corner_cut(c.at[TOP_RIGHT], top);
    int below_after = corner_cut(c.at[BOTTOM_RIGHT], bottom);

    *left = r.x + (before > below ? before : below);
    *right = r.x + r.w - (after > below_after ? after : below_after);
}

SMALL struct rect canvas_row(struct rect r, struct corners corners, int y) {
    int left = r.x, right = r.x + r.w;

    while (left < right && rounded_coverage(r, corners, left, y) < 0.5f)
        left++;
    while (left < right && rounded_coverage(r, corners, right - 1, y) < 0.5f)
        right--;
    return (struct rect){ left, y, right - left, 1 };
}

static float clip_coverage(const struct canvas *canvas, int x, int y) {
    /* A square clip covers every pixel it is asked about: callers only
     * reach pixels inside its rectangle. Skip the corner maths then. */
    if (!canvas->clipped || !canvas_rounded(canvas->clip_corners)) {
        return 1;
    }
    return rounded_coverage(canvas->clip, canvas->clip_corners, x, y);
}

/* Blend argb over pixel (x, y) at coverage 0..1, inside the clip. */
void canvas_blend(struct canvas *canvas, int x, int y, uint32_t argb,
                  float coverage) {
    coverage *= clip_coverage(canvas, x, y);
    if (coverage <= 0) {
        return;
    }

    uint32_t *pixel = canvas->pixels + (size_t)y * canvas->width + x;
    unsigned alpha = coverage >= 1 ? 255 : (unsigned)(coverage * 255 + 0.5f);
    *pixel = over(premultiply(argb, alpha), *pixel);
}

/* Pixels within half a thickness of the line are inside. */
void canvas_line(struct canvas *canvas, float x1, float y1, float x2, float y2,
                 float thickness, uint32_t argb) {
    float half = thickness / 2, dx = x2 - x1, dy = y2 - y1;
    float length2 = dx * dx + dy * dy, far = half + 1;
    struct rect r =
        canvas_bounds(canvas, canvas_rect(floorf(fminf(x1, x2) - half - 1),
                                          floorf(fminf(y1, y2) - half - 1),
                                          ceilf(fmaxf(x1, x2) + half + 1),
                                          ceilf(fmaxf(y1, y2) + half + 1)));

    for (int y = r.y; y < r.y + r.h; y++) {
        for (int x = r.x; x < r.x + r.w; x++) {
            float px = x + 0.5f - x1, py = y + 0.5f - y1;
            float t = length2 > 0 ? (px * dx + py * dy) / length2 : 0;
            t = fminf(fmaxf(t, 0), 1);
            px -= t * dx;
            py -= t * dy;
            if (px * px + py * py > far * far)
                continue; /* most of the box around a slanted line */
            float d = hypotf(px, py);
            canvas_blend(canvas, x, y, argb, fminf(half + 0.5f - d, 1));
        }
    }
}

void canvas_arc(struct canvas *canvas, struct rect r, float thickness,
                float from, float to, uint32_t argb) {
    const float turn = 6.28318531f;
    float half = thickness / 2;
    float radius = (float)(r.w < r.h ? r.w : r.h) / 2 - half;
    float cx = r.x + r.w / 2.0f, cy = r.y + r.h / 2.0f;
    bool whole = to - from >= 1;
    struct rect b = canvas_bounds(canvas, r);

    if (radius <= 0 || !(to > from))
        return;
    float ax = radius * sinf(from * turn), ay = -radius * cosf(from * turn);
    float bx = radius * sinf(to * turn), by = -radius * cosf(to * turn);
    for (int y = b.y; y < b.y + b.h; y++) {
        for (int x = b.x; x < b.x + b.w; x++) {
            float px = x + 0.5f - cx, py = y + 0.5f - cy;
            float d = fabsf(hypotf(px, py) - radius);
            if (d >= half + 0.5f)
                continue;
            if (!whole) {
                float at = atan2f(px, -py) / turn - from;
                /* Past its ends, the distance to the nearer. */
                if (at - floorf(at) > to - from)
                    d = fminf(hypotf(px - ax, py - ay),
                              hypotf(px - bx, py - by));
            }
            canvas_blend(canvas, x, y, argb, fminf(half + 0.5f - d, 1));
        }
    }
}

int scale_length(int logical, unsigned scale120) {
    int64_t scaled = (int64_t)logical * scale120;

    /* Round half away from zero, the same way for negative positions. */
    return (int)(scaled >= 0 ? (scaled + 60) / 120 : -((-scaled + 60) / 120));
}

struct rect scale_rect(struct rect r, unsigned scale120) {
    int x0 = scale_length(r.x, scale120);
    int y0 = scale_length(r.y, scale120);

    return (struct rect){ x0, y0, scale_length(r.x + r.w, scale120) - x0,
                          scale_length(r.y + r.h, scale120) - y0 };
}

void canvas_clear(struct canvas *canvas, uint32_t argb) {
    uint32_t pixel = premultiply(argb, 255);
    if (canvas->limited) {
        struct rect r = canvas->limit;
        for (int y = r.y; y < r.y + r.h; y++) {
            uint32_t *row = canvas->pixels + (size_t)y * canvas->width;
            for (int x = r.x; x < r.x + r.w; x++)
                row[x] = pixel;
        }
        return;
    }
    size_t count = (size_t)canvas->width * canvas->height;

    for (size_t i = 0; i < count; i++) {
        canvas->pixels[i] = pixel;
    }
}

/* Keep solid runs simple enough for the compiler to vectorize. */
static void fill_run(struct canvas *canvas, int y, int start, int end,
                     uint32_t argb, uint32_t src) {
    uint32_t *row = canvas->pixels + (size_t)y * canvas->width;
    if (canvas->clipped) {
        /* Only near the corners does the clip need working out. */
        int left, right;
        whole_run(canvas->clip, canvas->clip_corners, y, &left, &right);
        for (; start < end && start < left; start++)
            canvas_blend(canvas, start, y, argb, 1);
        for (; end > start && end > right; end--)
            canvas_blend(canvas, end - 1, y, argb, 1);
    }
    if ((src >> 24) == 255) {
        for (int x = start; x < end; x++) {
            row[x] = src;
        }
    } else {
        for (int x = start; x < end; x++) {
            row[x] = over(src, row[x]);
        }
    }
}

/* Clip once per image. Opaque pixels already have their final representation.
 */
void canvas_blit(struct canvas *canvas, struct rect r, const uint32_t *pixels) {
    struct rect area = canvas_bounds(canvas, r);
    if (!area.w || !area.h)
        return;
    for (int y = area.y; y < area.y + area.h; y++) {
        const uint32_t *src = pixels + (size_t)(y - r.y) * r.w + (area.x - r.x);
        uint32_t *dst = canvas->pixels + (size_t)y * canvas->width + area.x;
        /* Only near the corners does the clip need working out. */
        int left = area.x, right = area.x + area.w;
        if (canvas->clipped)
            whole_run(canvas->clip, canvas->clip_corners, y, &left, &right);
        left -= area.x;
        right -= area.x;
        for (int x = 0; x < area.w; x++) {
            uint32_t color = src[x];
            if (x < left || x >= right) {
                canvas_blend(canvas, area.x + x, y, color, 1);
                continue;
            }
            dst[x] = (color >> 24) == 255
                         ? color
                         : over(premultiply(color, 255), dst[x]);
        }
    }
}

static int nearest(float at, int size) {
    return at < 0 ? 0 : at >= (float)size ? size - 1 : (int)at;
}

void canvas_stretch(struct canvas *canvas, struct rect r,
                    const uint32_t *pixels, struct stretch from) {
    struct rect area = canvas_bounds(canvas, r);

    for (int y = area.y; y < area.y + area.h; y++) {
        float down = from.y + ((float)(y - r.y) + 0.5f) * from.step_y;
        const uint32_t *row =
            pixels + (size_t)nearest(down, from.h) * (size_t)from.w;
        for (int x = area.x; x < area.x + area.w; x++) {
            float across = from.x + ((float)(x - r.x) + 0.5f) * from.step_x;
            canvas_blend(canvas, x, y, row[nearest(across, from.w)], 1);
        }
    }
}

void canvas_fill(struct canvas *canvas, struct rect r, uint32_t argb) {
    uint32_t src = premultiply(argb, 255);

    r = canvas_bounds(canvas, r);
    for (int y = r.y; y < r.y + r.h; y++) {
        fill_run(canvas, y, r.x, r.x + r.w, argb, src);
    }
}

void canvas_erase(struct canvas *canvas, struct rect r,
                  struct corners corners) {
    struct rect c = canvas_bounds(canvas, r);

    for (int y = c.y; y < c.y + c.h; y++) {
        uint32_t *row = canvas->pixels + (size_t)y * canvas->width;
        int left, right, end = c.x + c.w;
        whole_run(r, corners, y, &left, &right);
        left = left > c.x ? left : c.x;
        right = right < end ? right : end;
        if (left < right)
            memset(row + left, 0, (size_t)(right - left) * sizeof *row);
        for (int x = c.x; x < end; x++) {
            if (x >= left && x < right) {
                x = right - 1;
                continue;
            }
            row[x] = fade(row[x], 1 - rounded_coverage(r, corners, x, y));
        }
    }
}

void canvas_round(struct canvas *canvas, struct corners corners) {
    struct rect r = { 0, 0, canvas->width, canvas->height };

    for (int y = 0; y < r.h; y++) {
        uint32_t *row = canvas->pixels + (size_t)y * r.w;
        int left, right;
        whole_run(r, corners, y, &left, &right);
        for (int x = 0; x < r.w; x++) {
            if (x == left && right > left)
                x = right;
            if (x < r.w)
                row[x] = fade(row[x], rounded_coverage(r, corners, x, y));
        }
    }
}

void canvas_fill_corners(struct canvas *canvas, struct rect r,
                         struct corners corners, uint32_t argb) {
    if (!canvas_rounded(corners)) {
        canvas_fill(canvas, r, argb);
        return;
    }

    /* Only the corner squares are partly covered; everything else is a
     * plain fill. Skipping the distance maths there makes big rounded
     * panels cheap. */
    uint32_t src = premultiply(argb, 255);
    struct rect c = canvas_bounds(canvas, r);
    for (int y = c.y; y < c.y + c.h; y++) {
        int x = c.x, end = c.x + c.w, left, right;
        whole_run(r, corners, y, &left, &right);
        right = right < end ? right : end;
        for (; x < end && x < left; x++) {
            canvas_blend(canvas, x, y, argb,
                         rounded_coverage(r, corners, x, y));
        }
        if (x < right) {
            fill_run(canvas, y, x, right, argb, src);
            x = right;
        }
        for (; x < end; x++) {
            canvas_blend(canvas, x, y, argb,
                         rounded_coverage(r, corners, x, y));
        }
    }
}

void canvas_fill_rounded(struct canvas *canvas, struct rect r, float radius,
                         uint32_t argb) {
    canvas_fill_corners(canvas, r, canvas_fit(r, canvas_corners(radius)), argb);
}

void canvas_outline(struct canvas *canvas, struct rect r, int thickness,
                    uint32_t argb) {
    int t = thickness;

    if (t < 1) {
        t = 1;
    }
    if (2 * t >= r.w || 2 * t >= r.h) {
        canvas_fill(canvas, r, argb);
        return;
    }
    canvas_fill(canvas, (struct rect){ r.x, r.y, r.w, t }, argb);
    canvas_fill(canvas, (struct rect){ r.x, r.y + r.h - t, r.w, t }, argb);
    canvas_fill(canvas, (struct rect){ r.x, r.y + t, t, r.h - 2 * t }, argb);
    canvas_fill(canvas, (struct rect){ r.x + r.w - t, r.y + t, t, r.h - 2 * t },
                argb);
}

uint32_t utf8_next(const char **text) {
    const unsigned char *s = (const unsigned char *)*text;
    uint32_t cp;
    int extra;

    if (s[0] == 0) {
        return 0;
    }
    if (s[0] < 0x80) {
        *text += 1;
        return s[0];
    }
    if (s[0] >= 0xc2 && s[0] <= 0xdf) {
        cp = s[0] & 0x1f;
        extra = 1;
    } else if (s[0] >= 0xe0 && s[0] <= 0xef) {
        cp = s[0] & 0x0f;
        extra = 2;
    } else if (s[0] >= 0xf0 && s[0] <= 0xf4) {
        cp = s[0] & 0x07;
        extra = 3;
    } else {
        *text += 1;
        return 0xfffd;
    }
    for (int i = 1; i <= extra; i++) {
        if ((s[i] & 0xc0) != 0x80) {
            *text += 1;
            return 0xfffd;
        }
        cp = cp << 6 | (s[i] & 0x3f);
    }
    /* Reject overlong forms, surrogates and values past U+10FFFF. */
    if ((extra == 2 && cp < 0x800) || (extra == 3 && cp < 0x10000) ||
        (cp >= 0xd800 && cp <= 0xdfff) || cp > 0x10ffff) {
        *text += 1;
        return 0xfffd;
    }
    *text += 1 + extra;
    return cp;
}

int canvas_text_width(const struct tiny_font *font, const char *text) {
    int advance = tiny_font_metrics(font).advance;
    int width = 0;

    /* The built-in font is monospace: every character is one advance. */
    while (utf8_next(&text)) {
        width += advance;
    }
    return width;
}

static bool in_word(uint32_t c, bool digits) {
    return c >= 0x80 || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (digits && c >= '0' && c <= '9');
}

int canvas_next_column(uint32_t c, int column, int tab) {
    return c == '\t' && tab ? (column / tab + 1) * tab : column + 1;
}

struct text_line canvas_next_line(const struct tiny_font *font,
                                  const char **text, int room, int tab) {
    int advance = tiny_font_metrics(font).advance;
    const char *p = *text, *resume = NULL; /* where to go on from a break */
    struct text_line line = { .start = p }, broken = { 0 };
    uint32_t before = ' ', c;

    for (;; before = c) {
        const char *at = p;
        c = utf8_next(&p);
        if (!c || c == '\n') {
            line.end = at;
            *text = c && (*p || tab) ? p : NULL;
            return line;
        }
        if (c == ' ' || (tab && c == '\t')) {
            if (before != ' ' && before != '\t') {
                broken = line;
                broken.end = at;
            }
            if (broken.end)
                resume = p;
            line.width =
                canvas_next_column(c, line.width / advance, tab) * advance;
            continue;
        }
        if (line.width + advance > room && broken.end) {
            *text = resume;
            return broken;
        }
        if (line.width + advance > room && tab && line.width) {
            line.end = *text = at;
            return line;
        }
        line.width += advance;
        const char *after = p;
        if (c == '-' && in_word(before, true) &&
            in_word(utf8_next(&after), false)) {
            broken = line;
            broken.end = resume = p;
        }
    }
}

void canvas_text(struct canvas *canvas, struct tiny_font *font, int x, int y,
                 const char *text, bool bold, uint32_t argb) {
    int advance = tiny_font_metrics(font).advance;
    uint32_t cp;
    struct rect area = canvas_bounds(
        canvas, (struct rect){ 0, 0, canvas->width, canvas->height });
    bool rounded = canvas->clipped && canvas_rounded(canvas->clip_corners);

    while ((cp = utf8_next(&text))) {
        const struct tiny_glyph *glyph = tiny_font_glyph(font, cp, bold);
        if (glyph) {
            int left = x + glyph->left;
            int top = y - glyph->top;
            int from = area.x > left ? area.x - left : 0;
            int to = area.x + area.w - left;
            to = to < glyph->width ? to : glyph->width;
            for (int gy = 0; from < to && gy < glyph->height; gy++) {
                int py = top + gy;
                if (py < area.y || py >= area.y + area.h) {
                    continue;
                }
                const uint8_t *alpha = glyph->alpha + (size_t)gy * glyph->width;
                for (int gx = from; gx < to; gx++) {
                    int px = left + gx;
                    if (!alpha[gx]) {
                        continue;
                    }
                    if (rounded) {
                        canvas_blend(canvas, px, py, argb, alpha[gx] / 255.0f);
                        continue;
                    }
                    uint32_t *pixel =
                        canvas->pixels + (size_t)py * canvas->width + px;
                    *pixel = over(premultiply(argb, alpha[gx]), *pixel);
                }
            }
        }
        x += advance;
    }
}
