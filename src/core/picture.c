/* PNG and JPEG files: their size, and their pixels scaled to where they are
 * shown. The decoder is stb_image, with limits of our own around it. SVG files
 * go on to svg.c. */
#define _GNU_SOURCE
#include "picture.h"
#include "svg.h"
#include <errno.h>
#include <malloc.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static const char picture_broken[] = "it is broken";
static const char picture_short[] = "it is cut short";

/* What stb_image may still allocate. A small file can ask for a lot: a PNG
 * unpacks to a thousand times its size. */
static size_t picture_left;
static bool picture_refused;

/* Zeroed, as a broken JPEG may not fill all it asked for. */
static void *picture_alloc(size_t size) {
    if (size > picture_left) {
        picture_refused = true;
        return NULL;
    }
    void *p = calloc(1, size);
    size_t got = p ? malloc_usable_size(p) : 0;
    picture_left -= got < picture_left ? got : picture_left;
    return p;
}

static void picture_free(void *p) {
    if (p)
        picture_left += malloc_usable_size(p);
    free(p);
}

static void *picture_realloc(void *old, size_t old_size, size_t size) {
    void *p = picture_alloc(size);
    if (p && old) {
        memcpy(p, old, old_size < size ? old_size : size);
        picture_free(old);
    }
    return p;
}

#define STBI_MALLOC(size) picture_alloc(size)
#define STBI_REALLOC_SIZED(p, old_size, size) picture_realloc(p, old_size, size)
#define STBI_REALLOC(p, size) picture_realloc(p, malloc_usable_size(p), size)
#define STBI_FREE(p) picture_free(p)
/* Stopping is better than writing where it shouldn't. */
#ifndef STBI_ASSERT
#define STBI_ASSERT(x) ((x) ? (void)0 : __builtin_trap())
#endif
#define STBI_MAX_DIMENSIONS PICTURE_MOST_SIDE
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#define STBI_NO_LINEAR
#define STBI_NO_HDR
#define STBI_NO_FAILURE_STRINGS
#define STBI_NO_THREAD_LOCALS
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
/* GCC warns of what is left out at the end of the file, so not popped. */
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wpedantic"
#ifdef __clang__
#if __has_warning("-Wunused-but-set-global")
#pragma clang diagnostic ignored "-Wunused-but-set-global"
#endif
#endif
#include "stb_image.h"
#pragma GCC diagnostic pop

/* Reading the size. */

static bool picture_get(const struct picture_source *source, size_t at,
                        void *to, size_t len) {
    if (at > source->size || len > source->size - at)
        return false;
    if (source->data) {
        memcpy(to, source->data + at, len);
        return true;
    }
    for (size_t got = 0; got < len;) {
        ssize_t n =
            pread(source->fd, (char *)to + got, len - got, (off_t)(at + got));
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0)
            return false;
        got += (size_t)n;
    }
    return true;
}

static unsigned picture_number(const unsigned char *bytes, int count,
                               bool little) {
    unsigned n = 0;
    for (int i = 0; i < count; i++)
        n = n << 8 | bytes[little ? count - 1 - i : i];
    return n;
}

/* Which way up a camera was, from the EXIF data at from: tag 0x112 of the
 * first list in what is laid out as a TIFF file. */
static int picture_turn(const struct picture_source *source, size_t from,
                        size_t len) {
    unsigned char b[14];
    if (len < 14 || !picture_get(source, from, b, 14) ||
        memcmp(b, "Exif\0", 6) || (b[6] != 'I' && b[6] != 'M'))
        return 1;
    bool little = b[6] == 'I';
    size_t tiff = from + 6, end = from + len;
    unsigned list = picture_number(b + 10, 4, little);
    if (list > len || tiff + list + 2 > end ||
        !picture_get(source, tiff + list, b, 2))
        return 1;
    unsigned count = picture_number(b, 2, little);
    size_t at = tiff + list + 2;
    for (unsigned i = 0; i < count && at + 12 <= end; i++, at += 12) {
        if (!picture_get(source, at, b, 12))
            break;
        unsigned value = picture_number(b + 8, 2, little);
        if (picture_number(b, 2, little) == 0x112)
            return value >= 1 && value <= 8 ? (int)value : 1;
    }
    return 1;
}

/* A JPEG is a list of parts: a marker, 0xff and a byte, then a length. Stop at
 * the size, or with whole, go through to the end. */
static const char *picture_read_jpeg(const struct picture_source *source,
                                     struct picture_info *info, bool whole) {
    enum { MOST_PARTS = 1000, MOST_SCANS = 100 };
    size_t at = 2;
    int scans = 0;

    info->turn = 1;
    for (int part = 0; part < MOST_PARTS; part++) {
        unsigned char b[6];
        do {
            if (!picture_get(source, at, b, 2))
                return picture_short;
            if (b[0] != 0xff)
                return picture_broken;
            at++;
        } while (b[1] == 0xff);
        unsigned kind = b[1];
        at++;
        if (kind == 0xd9)
            return info->width && scans ? NULL : picture_broken;
        if (!picture_get(source, at, b, 2))
            return picture_short;
        size_t len = picture_number(b, 2, false);
        if (len < 2)
            return picture_broken;
        if (kind == 0xe1 && !info->width)
            info->turn = picture_turn(source, at + 2, len - 2);
        if (kind >= 0xc0 && kind <= 0xcf && kind != 0xc4 && kind != 0xc8 &&
            kind != 0xcc) {
            if (kind > 0xc2)
                return "Swan can't read this kind of JPEG";
            if (info->width || len < 8)
                return picture_broken;
            if (!picture_get(source, at + 2, b, 5))
                return picture_short;
            info->height = (float)picture_number(b + 1, 2, false);
            info->width = (float)picture_number(b + 3, 2, false);
            if (!info->width || !info->height)
                return picture_broken;
            if (!whole)
                return NULL;
        }
        at += len;
        if (kind != 0xda)
            continue;
        /* The pixels, up to a marker that isn't part of them. Each scan goes
         * over the whole picture, so a small file with many takes forever. */
        if (!info->width)
            return picture_broken;
        if (++scans > MOST_SCANS)
            return "it has too many scans";
        while (whole) {
            const unsigned char *next =
                at < source->size
                    ? memchr(source->data + at, 0xff, source->size - at)
                    : NULL;
            if (!next || next + 1 == source->data + source->size)
                return picture_short;
            at = (size_t)(next - source->data);
            if (next[1] && (next[1] < 0xd0 || next[1] > 0xd7))
                break;
            at += 2;
        }
    }
    return picture_broken;
}

/* The size of an SVG is in its first tag. */
static const char *picture_read_svg(const struct picture_source *source,
                                    struct picture_info *info) {
    size_t size = source->size < SVG_HEAD ? source->size : SVG_HEAD;
    unsigned char *head = NULL;
    const char *wrong = "out of memory";

    if (source->size > SVG_MOST_BYTES)
        return "the file is over 16 MB, too much for an SVG";
    if (source->data || (head = malloc(size)))
        wrong = head && !picture_get(source, 0, head, size)
                    ? picture_short
                    : sw__svg_size(head ? head : source->data, size,
                                   &info->width, &info->height);
    free(head);
    info->svg = true;
    return wrong;
}

static const char *picture_read(const struct picture_source *source,
                                struct picture_info *info, bool whole) {
    unsigned char b[64];
    const char *wrong = NULL;

    *info = (struct picture_info){ .turn = 1 };
    if (source->size > PICTURE_MOST_BYTES)
        return "the file is over 128 MB";
    if (picture_get(source, 0, b, 3) && !memcmp(b, "\xff\xd8\xff", 3)) {
        info->jpeg = true;
        wrong = picture_read_jpeg(source, info, whole);
    } else if (picture_get(source, 0, b, 8) &&
               !memcmp(b, "\x89PNG\r\n\x1a\n", 8)) {
        if (!picture_get(source, 0, b, 24))
            return picture_short;
        unsigned w = picture_number(b + 16, 4, false);
        unsigned h = picture_number(b + 20, 4, false);
        if (memcmp(b + 12, "IHDR", 4) || !w || !h || w > INT32_MAX ||
            h > INT32_MAX)
            return picture_broken;
        info->width = (float)w;
        info->height = (float)h;
    } else {
        size_t start = source->size < sizeof b ? source->size : sizeof b;
        if (picture_get(source, 0, b, start) && sw__svg_is(b, start))
            return picture_read_svg(source, info);
        return "it isn't a PNG, a JPEG or an SVG";
    }
    if (wrong)
        return wrong;
    if (info->width > PICTURE_MOST_SIDE || info->height > PICTURE_MOST_SIDE ||
        info->width * info->height > PICTURE_MOST_PIXELS)
        return "it has over 64 million pixels";
    if (info->turn > 4) {
        float width = info->width;
        info->width = info->height;
        info->height = width;
    }
    return NULL;
}

const char *sw__picture_info(const struct picture_source *source,
                             struct picture_info *info) {
    return picture_read(source, info, false);
}

/* Scaling. */

/* The pixels that make up one of the result, and how much of each. */
struct picture_span {
    int first, count;
    float *weights;
};

/* Each pixel of the result covers from / to of those in the picture: their
 * average, by how much of each is in it. For a larger result that is a width of
 * one, which blends the two nearest. */
static struct picture_span picture_span(float start, float from, int to, int i,
                                        int size, float *weights) {
    float step = from / (float)to, width = step > 1 ? step : 1;
    float left = start + ((float)i + 0.5f) * step - width / 2;
    float right = left + width;
    int first = (int)floorf(left), last = (int)ceilf(right) - 1;
    float sum = 0;

    first = first < 0 ? 0 : first > size - 1 ? size - 1 : first;
    last = last < first ? first : last > size - 1 ? size - 1 : last;
    for (int k = first; k <= last; k++) {
        float part = fminf(right, (float)(k + 1)) - fmaxf(left, (float)k);
        sum += weights[k - first] = fmaxf(part, 0);
    }
    if (sum <= 0)
        sum = weights[0] = 1;
    for (int k = first; k <= last; k++)
        weights[k - first] /= sum;
    return (struct picture_span){ first, last - first + 1, weights };
}

/* One row of the picture as w pixels of alpha, red, green and blue, all by
 * their alpha, so that what is clear has no colour. */
static void picture_row(const unsigned char *row, int channels,
                        const struct picture_span *spans, int w, float *out) {
    for (int x = 0; x < w; x++, out += 4) {
        const struct picture_span *s = &spans[x];
        const unsigned char *p = row + (size_t)s->first * (size_t)channels;
        float a = 0, r = 0, g = 0, b = 0;
        for (int k = 0; k < s->count; k++, p += channels) {
            float weight = s->weights[k];
            int green = channels > 2 ? 1 : 0;
            if (channels == 2 || channels == 4)
                weight *= (float)p[channels - 1] * (1 / 255.0f);
            a += weight;
            r += weight * (float)p[0];
            g += weight * (float)p[green];
            b += weight * (float)p[2 * green];
        }
        out[0] = a;
        out[1] = r;
        out[2] = g;
        out[3] = b;
    }
}

static uint32_t picture_byte(float v) {
    return v <= 0 ? 0 : v >= 255 ? 255 : (uint32_t)(v + 0.5f);
}

static uint32_t picture_pixel(const float *sum) {
    uint32_t a = picture_byte(sum[0] * 255);
    if (!a)
        return 0;
    return a << 24 | picture_byte(sum[1] / sum[0]) << 16 |
           picture_byte(sum[2] / sum[0]) << 8 | picture_byte(sum[3] / sum[0]);
}

/* Where pixel (x, y) of w x h ones goes in the picture the right way up, by
 * EXIF's orientation. */
static size_t picture_place(int turn, int x, int y, int w, int h) {
    bool swapped = turn > 4;
    int across = swapped ? y : x, down = swapped ? x : y;
    int width = swapped ? h : w, height = swapped ? w : h;

    if (turn == 2 || turn == 3 || turn == 6 || turn == 7)
        across = width - 1 - across;
    if (turn == 3 || turn == 4 || turn == 7 || turn == 8)
        down = height - 1 - down;
    return (size_t)down * (size_t)width + (size_t)across;
}

/* part, w and h are as the picture is stored. */
static bool picture_scale(const unsigned char *data, int width, int height,
                          int channels, struct picture_part part, int turn,
                          uint32_t *pixels, int w, int h) {
    size_t wide = (size_t)ceilf(fmaxf(part.w / (float)w, 1)) + 2;
    size_t tall = (size_t)ceilf(fmaxf(part.h / (float)h, 1)) + 2;
    struct picture_span *spans = malloc((size_t)w * sizeof *spans);
    float *weights = malloc((size_t)w * wide * sizeof *weights);
    float *down = malloc(tall * sizeof *down);
    /* Two rows of the picture, as the next result often needs one again, and
     * the sum. */
    float *rows = malloc((size_t)w * 12 * sizeof *rows);
    bool ok = spans && weights && down && rows;
    int kept[2] = { -1, -1 }, next = 0;

    for (int x = 0; ok && x < w; x++)
        spans[x] = picture_span(part.x, part.w, w, x, width,
                                weights + (size_t)x * wide);
    for (int y = 0; ok && y < h; y++) {
        struct picture_span s =
            picture_span(part.y, part.h, h, y, height, down);
        float *sum = rows + (size_t)w * 8;
        memset(sum, 0, (size_t)w * 4 * sizeof *sum);
        for (int k = 0; k < s.count; k++) {
            int line = s.first + k;
            int slot = kept[0] == line ? 0 : kept[1] == line ? 1 : -1;
            if (slot < 0) {
                slot = next;
                next = !next;
                kept[slot] = line;
                picture_row(data +
                                (size_t)line * (size_t)width * (size_t)channels,
                            channels, spans, w, rows + (size_t)w * 4 * slot);
            }
            const float *row = rows + (size_t)w * 4 * slot;
            for (int i = 0; i < 4 * w; i++)
                sum[i] += row[i] * down[k];
        }
        for (int x = 0; x < w; x++)
            pixels[picture_place(turn, x, y, w, h)] =
                picture_pixel(sum + 4 * x);
    }
    free(rows);
    free(down);
    free(weights);
    free(spans);
    return ok;
}

const char *sw__picture_draw(const struct picture_source *source,
                             const struct picture_info *info,
                             struct picture_part part, uint32_t *pixels, int w,
                             int h, unsigned *lacks) {
    struct picture_info now;
    const char *wrong = picture_read(source, &now, true);
    *lacks = 0;
    if (wrong)
        return wrong;
    if (now.svg)
        return sw__svg_draw(source->data, source->size, part, pixels, w, h,
                            lacks);
    bool swapped = info->turn > 4;
    int width = (int)(swapped ? info->height : info->width);
    int height = (int)(swapped ? info->width : info->height);
    int got_w = 0, got_h = 0, channels = 0; /* GCC 13 warns without */

    picture_left = PICTURE_MOST_MEMORY;
    picture_refused = false;
    unsigned char *data = stbi_load_from_memory(source->data, (int)source->size,
                                                &got_w, &got_h, &channels, 0);
    if (!data)
        return picture_refused ? "it needs over 512 MB of memory"
                               : picture_broken;
    if (got_w != width || got_h != height) {
        wrong = picture_broken;
    } else {
        /* The part as it is stored. */
        if (swapped)
            part = (struct picture_part){ part.y, part.x, part.h, part.w };
        int turn = info->turn;
        if (turn == 2 || turn == 3 || turn == 7 || turn == 8)
            part.x = (float)width - part.x - part.w;
        if (turn == 3 || turn == 4 || turn == 6 || turn == 7)
            part.y = (float)height - part.y - part.h;
        if (!picture_scale(data, width, height, channels, part, turn, pixels,
                           swapped ? h : w, swapped ? w : h))
            wrong = "out of memory";
    }
    picture_free(data);
    return wrong;
}
