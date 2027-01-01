/* sw_img: reading and scaling pictures, broken ones too, where they go in the
 * layout, and decoding them on a thread with a real event loop. The pictures
 * are made here. */
#define _GNU_SOURCE
#include "golden.h"
#include "picture.h"
#include "stb_image_write.h"
#include "window.h"
/* To see what is kept, and to wait less for it to be freed. */
#define IMG_KEEP 300
#include "../src/core/img.c"
#include <dirent.h>
#include <fcntl.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

/* So much of what was freed does ASan keep, to notice when it is used. By
 * default it is 256 MB, for a test that needs 100. */
const char *__asan_default_options(void);
const char *__asan_default_options(void) {
    return "quarantine_size_mb=64";
}

static int failures;
#define CHECK(x)                                                               \
    do {                                                                       \
        if (!(x)) {                                                            \
            fprintf(stderr, "tests/img-test.c:%d: %s\n", __LINE__, #x);        \
            failures++;                                                        \
        }                                                                      \
    } while (0)

SW_IMAGE(embedded, "docs/gallery/swatches.png");
SW_IMAGE(drawing, "tests/picture.svg");

/* A file in memory. */
struct bytes {
    unsigned char *data;
    size_t size;
};

static void add_bytes(void *to, void *data, int size) {
    struct bytes *b = to;
    /* It grows at each power of two. ASan keeps every one that is left. */
    size_t room = b->size ? 64 : 0, need = b->size + (size_t)size;
    while (room && room < b->size)
        room *= 2;
    if (need > room) {
        for (room = 64; room < need;)
            room *= 2;
        b->data = realloc(b->data, room);
    }
    memcpy(b->data + b->size, data, (size_t)size);
    b->size += (size_t)size;
}

/* pixels are 0xAARRGGBB; channels is 1 to 4. */
static struct bytes encode(const uint32_t *pixels, int w, int h, int channels,
                           bool jpeg) {
    unsigned char *raw = malloc((size_t)w * (size_t)h * 4), *p = raw;
    for (int i = 0; i < w * h; i++) {
        uint32_t c = pixels[i];
        *p++ = (unsigned char)(c >> 16);
        if (channels > 2) {
            *p++ = (unsigned char)(c >> 8);
            *p++ = (unsigned char)c;
        }
        if (channels == 2 || channels == 4)
            *p++ = (unsigned char)(c >> 24);
    }
    struct bytes b = { 0 };
    if (jpeg)
        stbi_write_jpg_to_func(add_bytes, &b, w, h, channels, raw, 95);
    else
        stbi_write_png_to_func(add_bytes, &b, w, h, channels, raw,
                               w * channels);
    free(raw);
    return b;
}

static struct picture_source source_of(struct bytes b) {
    return (struct picture_source){ .data = b.data, .size = b.size, .fd = -1 };
}

/* What the last SVG had in it that isn't drawn. */
static unsigned lacks;

/* Draw all of b at w x h. */
static const char *draw_all(struct bytes b, uint32_t *out, int w, int h) {
    struct picture_source source = source_of(b);
    struct picture_info info;
    const char *wrong = sw__picture_info(&source, &info);
    if (wrong)
        return wrong;
    return sw__picture_draw(
        &source, &info,
        (struct picture_part){ 0, 0, (float)info.width, (float)info.height },
        out, w, h, &lacks);
}

static bool near(uint32_t a, uint32_t b, int most) {
    for (int shift = 0; shift < 32; shift += 8)
        if (abs((int)(a >> shift & 255) - (int)(b >> shift & 255)) > most)
            return false;
    return true;
}

/* Four quarters: red, green, blue, white. */
static uint32_t *quarters(int w, int h) {
    static const uint32_t colors[] = { 0xffff0000, 0xff00ff00, 0xff0000ff,
                                       0xffffffff };
    uint32_t *p = malloc((size_t)w * (size_t)h * sizeof *p);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++)
            p[y * w + x] = colors[(y >= h / 2) * 2 + (x >= w / 2)];
    return p;
}

static void test_scaling(void) {
    uint32_t out[64];

    /* As it is, for every number of channels. */
    static const uint32_t some[] = { 0xff102030, 0x80ff8000, 0x00000000,
                                     0xffffffff, 0x01ff0000, 0xff000000 };
    struct bytes b = encode(some, 3, 2, 4, false);
    CHECK(!draw_all(b, out, 3, 2) && !memcmp(out, some, sizeof some));
    free(b.data);
    static const uint32_t grey[] = { 0xff101010, 0x80ffffff };
    for (int channels = 1; channels <= 3; channels++) {
        b = encode(grey, 2, 1, channels, false);
        CHECK(!draw_all(b, out, 2, 1) && out[0] == grey[0]);
        CHECK(out[1] == (channels == 2 ? 0x80ffffff : 0xffffffff));
        free(b.data);
    }

    /* Smaller is the average, not one of them. */
    uint32_t board[36];
    for (int i = 0; i < 36; i++)
        board[i] = (i / 6 + i) % 2 ? 0xffffffff : 0xff000000;
    b = encode(board, 6, 6, 3, false);
    CHECK(!draw_all(b, out, 1, 1) && out[0] == 0xff808080);
    CHECK(!draw_all(b, out, 3, 3) && out[0] == 0xff808080 && out[8] == out[0]);
    /* 6 to 4: one and a half of each. */
    CHECK(!draw_all(b, out, 4, 1) && near(out[0], 0xff808080, 1));
    free(b.data);

    /* What is clear has no colour to give. */
    static const uint32_t edge[] = { 0xffff0000, 0x0000ff00 };
    b = encode(edge, 2, 1, 4, false);
    CHECK(!draw_all(b, out, 1, 1) && out[0] == 0x80ff0000);
    /* Larger blends the two nearest, and the edges stay. */
    static const uint32_t pair[] = { 0xff000000, 0xffc8c8c8 };
    free(b.data);
    b = encode(pair, 2, 1, 3, false);
    CHECK(!draw_all(b, out, 4, 2) && out[0] == pair[0] && out[3] == pair[1]);
    CHECK(out[1] == 0xff323232 && out[2] == 0xff969696 && out[5] == out[1]);
    free(b.data);

    /* Part of one. */
    uint32_t *four = quarters(8, 8);
    b = encode(four, 8, 8, 3, false);
    struct picture_source source = source_of(b);
    struct picture_info info;
    CHECK(!sw__picture_info(&source, &info) && info.width == 8);
    CHECK(!sw__picture_draw(&source, &info, (struct picture_part){ 4, 0, 4, 4 },
                            out, 2, 2, &lacks));
    CHECK(out[0] == 0xff00ff00 && out[3] == 0xff00ff00);
    free(b.data);
    free(four);
}

/* A camera on its side says so in EXIF. */
static void test_turned(void) {
    /* The colours of the quarters, in the order of the letters, once it is the
     * right way up. */
    static const char *const expected[] = { "RGBW", "GRWB", "WBGR", "BWRG",
                                            "RBGW", "BRWG", "WGBR", "GWRB" };
    uint32_t *four = quarters(32, 16), out[8];
    struct bytes plain = encode(four, 32, 16, 3, true);

    for (int turn = 1; turn <= 8; turn++) {
        for (int little = 0; little < 2; little++) {
            unsigned char exif[] = {
                0xff, 0xe1, 0, 34, 'E', 'x', 'i', 'f', 0, 0,
                'M',  'M',  0, 42, 0,   0,   0,   8,   0, 1,
                1,    0x12, 0, 3,  0,   0,   0,   1,   0, (unsigned char)turn,
                0,    0,    0, 0,  0,   0,
            };
            if (little) {
                static const unsigned char list[] = {
                    'I', 'I', 42, 0, 8, 0, 0, 0, 1, 0, 0x12, 1, 3, 0, 1, 0, 0, 0
                };
                memcpy(exif + 10, list, sizeof list);
                exif[28] = (unsigned char)turn;
                exif[29] = 0;
            }
            exif[3] = sizeof exif - 2;
            struct bytes b = { 0 };
            add_bytes(&b, plain.data, 2);
            add_bytes(&b, exif, sizeof exif);
            add_bytes(&b, plain.data + 2, (int)plain.size - 2);
            struct picture_source source = source_of(b);
            struct picture_info info;
            CHECK(!sw__picture_info(&source, &info) && info.turn == turn);
            CHECK(info.width == (turn > 4 ? 16 : 32));
            CHECK(!draw_all(b, out, 2, 2));
            for (int i = 0; i < 4; i++) {
                char c = expected[turn - 1][i];
                CHECK(near(out[i],
                           c == 'R'   ? 0xffff0000
                           : c == 'G' ? 0xff00ff00
                           : c == 'B' ? 0xff0000ff
                                      : 0xffffffff,
                           12));
            }
            /* The top half of it, in its own two colours. */
            CHECK(!sw__picture_draw(
                &source, &info,
                (struct picture_part){ 0, 0, (float)info.width,
                                       (float)info.height / 2 },
                out + 4, 2, 1, &lacks));
            CHECK(near(out[4], out[0], 12) && near(out[5], out[1], 12));
            free(b.data);
        }
    }
    free(plain.data);
    free(four);
}

static void test_broken(void) {
    uint32_t *four = quarters(40, 24), out[64];
    struct bytes png = encode(four, 40, 24, 4, false);
    struct bytes jpeg = encode(four, 40, 24, 3, true);

    /* However short it is cut. The last 12 bytes of a PNG only end it. */
    for (size_t size = 0; size < png.size - 12; size++) {
        /* A copy, so that reading past its end is noticed. */
        struct bytes cut = { malloc(size + !size), size };
        memcpy(cut.data, png.data, size);
        CHECK(draw_all(cut, out, 8, 8));
        free(cut.data);
    }
    for (size_t size = 0; size < jpeg.size; size++) {
        struct bytes cut = { malloc(size + !size), size };
        memcpy(cut.data, jpeg.data, size);
        CHECK(draw_all(cut, out, 8, 8));
        free(cut.data);
    }
    /* Any byte changed: it may still be a picture, or not. */
    for (int which = 0; which < 2; which++) {
        struct bytes b = which ? jpeg : png;
        for (size_t at = 0; at < b.size; at++) {
            unsigned char was = b.data[at];
            static const unsigned char other[] = { 0, 0xff, 0x80, 1 };
            for (int k = 0; k < 4; k++) {
                b.data[at] = other[k] ^ (k > 1 ? was : 0);
                struct picture_source source = source_of(b);
                struct picture_info info;
                /* Large ones only take long. */
                if (sw__picture_info(&source, &info) ||
                    info.width * info.height < 1000000)
                    draw_all(b, out, 8, 8);
            }
            b.data[at] = was;
        }
        CHECK(!draw_all(b, out, 8, 8));
    }

    /* Too large to try. */
    struct picture_source source = source_of(png);
    struct picture_info info;
    memcpy(png.data + 16, "\0\1\0\0\0\0\0\1", 8);
    CHECK(strstr(sw__picture_info(&source, &info), "64 million"));
    memcpy(png.data + 16, "\0\0\x40\0\0\0\x40\0", 8);
    CHECK(strstr(sw__picture_info(&source, &info), "64 million"));
    memcpy(png.data + 16, "\xff\xff\xff\xff\0\0\0\1", 8);
    CHECK(sw__picture_info(&source, &info));
    memcpy(png.data + 16, "\0\0\0\0\0\0\0\1", 8);
    CHECK(sw__picture_info(&source, &info));
    /* 7000 x 7000 of 8 bytes each is under that, but needs too much memory. */
    memcpy(png.data + 16, "\0\0\x1b\x58\0\0\x1b\x58\x10", 9);
    CHECK(!sw__picture_info(&source, &info));
    CHECK(draw_all(png, out, 8, 8));

    /* A JPEG that says the same again and again. */
    size_t scan = 0;
    for (size_t i = 0; i + 1 < jpeg.size; i++)
        if (jpeg.data[i] == 0xff && jpeg.data[i + 1] == 0xda)
            scan = i;
    CHECK(scan);
    struct bytes many = { 0 };
    add_bytes(&many, jpeg.data, (int)jpeg.size - 2);
    for (int i = 0; i < 100; i++)
        add_bytes(&many, jpeg.data + scan, (int)(jpeg.size - 2 - scan));
    add_bytes(&many, "\xff\xd9", 2);
    CHECK(strstr(draw_all(many, out, 8, 8), "scans"));
    free(many.data);

    CHECK(strstr(
        draw_all((struct bytes){ (unsigned char *)"GIF89a..", 8 }, out, 8, 8),
        "PNG"));
    free(png.data);
    free(jpeg.data);
    free(four);
}

/* SVG. */

static const char *svg_text(const char *text, uint32_t *out, int w, int h) {
    struct bytes b = { (unsigned char *)(uintptr_t)text, strlen(text) };
    return draw_all(b, out, w, h);
}

#define SVG(box, inside)                                                       \
    "<svg xmlns='http://www.w3.org/2000/svg' viewBox='" box "'>" inside "</"   \
    "svg>"

static bool svg_is(const char *text, int w, int h, const uint32_t *expected) {
    uint32_t out[64];
    const char *wrong = svg_text(text, out, w, h);
    bool same = !wrong && !lacks;
    for (int i = 0; same && i < w * h; i++)
        same = near(out[i], expected[i], 1);
    if (!same) {
        fprintf(stderr, "img-test: %s\n%s, lacks %x:", text,
                wrong ? wrong : "drawn", lacks);
        for (int i = 0; !wrong && i < w * h; i++)
            fprintf(stderr, " %08x", out[i]);
        fputc('\n', stderr);
    }
    return same;
}
#define ROW(...) ((const uint32_t[]){ __VA_ARGS__ })

static void test_svg(void) {
    const uint32_t red = 0xffff0000, blue = 0xff0000ff, black = 0xff000000;

    /* Shapes and paths, colours, and what wins. */
    CHECK(svg_is(SVG("0 0 4 1", "<rect x='1' width='2' height='1'/>"), 4, 1,
                 ROW(0, black, black, 0)));
    CHECK(svg_is(SVG("0 0 4 1", "<path fill='red' d='M1 0h2v1h-2'/>"), 4, 1,
                 ROW(0, red, red, 0)));
    CHECK(
        svg_is(SVG("0 0 40 10", "<path fill='#f00' d='M1e1 0H.25e+2V10H10z'/>"),
               4, 1, ROW(0, red, 0x80ff0000, 0)));
    CHECK(svg_is(SVG("0 0 2 1", "<g fill='red'><path style='fill: blue "
                                "!important' fill='lime' d='M0 0h1v1H0'/>"
                                "<path d='M1 0h1v1H1'/></g>"),
                 2, 1, ROW(blue, red)));
    CHECK(svg_is(SVG("0 0 3 1", "<path fill='rgb(255, 0,0)' d='M0 0h1v1H0'/>"
                                "<path fill='rgb(100% 0% 0% / 50%)' "
                                "d='M1 0h1v1H1'/><path color='#0000ff80' "
                                "fill='currentColor' d='M2 0h1v1H2'/>"),
                 3, 1, ROW(red, 0x80ff0000, 0x800000ff)));
    CHECK(svg_is(SVG("0 0 2 1", "<polygon points='0,0 1,0 1,1 0,1'/>"
                                "<path display='none' d='M0 0h9v9'/>"
                                "<g visibility='hidden'><path d='M0 0h9v9'/>"
                                "</g><defs><path d='M0 0h9v9'/></defs>"),
                 2, 1, ROW(black, 0)));

    /* Both fill rules, where a square is inside another. */
#define TWICE "d='M0 0h3v1H0zM1 0h1v1H1z'/>"
    CHECK(
        svg_is(SVG("0 0 3 1", "<path " TWICE), 3, 1, ROW(black, black, black)));
    CHECK(svg_is(SVG("0 0 3 1", "<path fill-rule='evenodd' " TWICE), 3, 1,
                 ROW(black, 0, black)));
    CHECK(svg_is(SVG("0 0 3 1", "<path d='M0 0h3v1H0zM1 0v1h1V0z'/>"), 3, 1,
                 ROW(black, 0, black)));

    /* Lines: width, ends, corners, and a dot. */
#define LINE(more) "<path d='M2 1h2' stroke='red' " more "/>"
    CHECK(svg_is(SVG("0 0 6 2", LINE("stroke-width='2'")), 6, 1,
                 ROW(0, 0, red, red, 0, 0)));
    CHECK(svg_is(SVG("0 0 6 2", LINE("stroke-width='2' "
                                     "stroke-linecap='square'")),
                 6, 1, ROW(0, red, red, red, red, 0)));
    CHECK(svg_is(SVG("0 0 1 3", "<path d='M.5 1.5h0' stroke='red' "
                                "stroke-linecap='square'/>"),
                 1, 3, ROW(0, red, 0)));
#define CORNER(more)                                                           \
    SVG("0 0 2 2", "<path d='M1 9V1h9' fill='none' stroke='red' "              \
                   "stroke-width='2' " more "/>")
    CHECK(svg_is(CORNER(""), 2, 2, ROW(red, red, red, red)));
    CHECK(svg_is(CORNER("stroke-linejoin='bevel'"), 2, 2,
                 ROW(0x80ff0000, red, red, red)));
    CHECK(svg_is(CORNER("stroke-miterlimit='1'"), 2, 2,
                 ROW(0x80ff0000, red, red, red)));
    uint32_t out[64];
    CHECK(!svg_text(CORNER("stroke-linejoin='round'"), out, 2, 2) &&
          near(out[0], 0xc3ff0000, 2)); /* a quarter of a circle */

    /* Transforms: the last is done first. */
    CHECK(svg_is(SVG("0 0 4 1", "<g transform='translate(1) scale(2 1)'>"
                                "<path transform='rotate(180 .5 .5)' "
                                "d='M0 0h1v1H0'/></g>"),
                 4, 1, ROW(0, black, black, 0)));
    /* What overlaps in a group isn't seen through it. */
    CHECK(svg_is(SVG("0 0 3 1", "<g opacity='.5'><path d='M0 0h2v1H0'/>"
                                "<path fill='red' d='M1 0h2v1H1'/></g>"),
                 3, 1, ROW(0x80000000, 0x80ff0000, 0x80ff0000)));

    /* Gradients: along a line, repeated, and with the stops of another. */
#define STOPS                                                                  \
    "<linearGradient id='a'><stop stop-color='red'/><stop offset='1' "         \
    "stop-color='blue'/></linearGradient>"
#define ALL "<path fill='url(#b)' d='M0 0h4v1H0'/>"
    CHECK(svg_is(SVG("0 0 4 1", STOPS "<path fill='url(#a)' d='M0 0h4v1H0'/>"),
                 4, 1, ROW(0xffdf0020, 0xff9f0060, 0xff60009f, 0xff2000df)));
    CHECK(svg_is(SVG("0 0 4 1",
                     ALL STOPS "<linearGradient id='b' href='#a' x2='.5' "
                               "spreadMethod='reflect'/>"),
                 4, 1, ROW(0xffbf0040, 0xff4000bf, 0xff4000bf, 0xffbf0040)));
    CHECK(svg_is(SVG("0 0 4 1", ALL STOPS
                     "<radialGradient id='b' xlink:href='#a' cx='0' cy='.5' "
                     "r='2' gradientUnits='userSpaceOnUse'/>"),
                 4, 1, ROW(0xffbf0040, 0xff4000bf, blue, blue)));
    /* Links in a circle end, and a gradient that isn't there. */
    CHECK(svg_is(SVG("0 0 4 1", "<linearGradient id='b' href='#b'/>" ALL), 4, 1,
                 ROW(0, 0, 0, 0)));
    CHECK(svg_is(SVG("0 0 1 1", "<path fill='url(#no) red' d='M0 0h1v1H0'/>"),
                 1, 1, ROW(red)));

    /* Its size: its own, that of its box, or one of them and the shape. */
    static const struct {
        const char *text;
        float w, h;
    } sizes[] = {
        { "<svg viewBox='0 0 12 6.5'/>", 12, 6.5f },
        { "\xef\xbb\xbf<?xml version='1.0'?>\n<!-- <svg> -->\n<!DOCTYPE svg "
          "[<!ENTITY a 'b>'>]>\n<svg width='30px' height='1in'/>",
          30, 96 },
        { "<svg width='24' viewBox='0,0,12,6'/>", 24, 12 },
        { "<svg width='100%' height='100%' viewBox='0 0 12 6'/>", 12, 6 },
        { "<svg width='1e6' height='1e6'/>", 65535, 65535 },
        { "<svg/>", 0, 0 },
        { "<svg viewBox='0 0 0 6'/>", 0, 0 },
        { "<svg viewBox='0 0 1e6 1'/>", 0, 0 },
        { "<svg viewBox='0 0 nan inf'/>", 0, 0 },
        { "<html><svg viewBox='0 0 1 1'/></html>", 0, 0 },
        { "<svg viewBox='0 0 1 1'", 0, 0 },
    };
    for (size_t i = 0; i < sizeof sizes / sizeof *sizes; i++) {
        struct picture_source source = {
            .data = (const unsigned char *)sizes[i].text,
            .size = strlen(sizes[i].text),
            .fd = -1,
        };
        struct picture_info info;
        const char *wrong = sw__picture_info(&source, &info);
        if (!wrong != (sizes[i].w > 0) ||
            (!wrong && (fabsf(info.width - sizes[i].w) > 0.01f ||
                        fabsf(info.height - sizes[i].h) > 0.01f))) {
            fprintf(stderr, "img-test: %s is %s, %g x %g\n", sizes[i].text,
                    wrong ? wrong : "ok", (double)info.width,
                    (double)info.height);
            failures++;
        }
    }
    /* A box of another shape goes in the middle, or where it says. */
#define FIT(how)                                                               \
    "<svg width='4' height='1' viewBox='0 0 1 1'" how                          \
    "><path d='M0 0h1v1H0'/></svg>"
    CHECK(svg_is(FIT(" preserveAspectRatio='xMinYMin'"), 4, 1,
                 ROW(black, 0, 0, 0)));
    CHECK(svg_is(FIT(" preserveAspectRatio='none'"), 4, 1,
                 ROW(black, black, black, black)));
    CHECK(svg_is(
        FIT(""), 8, 2,
        ROW(0, 0, 0, black, black, 0, 0, 0, 0, 0, 0, black, black, 0, 0, 0)));

    /* What isn't drawn is said, unless it wouldn't be seen. */
    static const struct {
        const char *text, *lack;
    } undrawn[] = {
        { SVG("0 0 1 1", "<text>a</text>"), "text" },
        { SVG("0 0 1 1", "<use href='#a'/>"), "use" },
        { SVG("0 0 1 1", "<style>path { fill: red }</style>"), "style sheet" },
        { SVG("0 0 1 1", "<path clip-path='url(#a)'/>"), "clip-path" },
        { SVG("0 0 1 1", "<g style='filter:url(#a)'/>"), "filter" },
        { SVG("0 0 1 1", "<path stroke='red' stroke-dasharray='1'/>"),
          "stroke-dasharray" },
        { SVG("0 0 1 1", "<pattern id='a'/><path fill='url(#a)'/>"),
          "pattern" },
        { SVG("0 0 1 1", "<path fill='hsl(0 0 0)'/>"), "one of its colours" },
        { SVG("0 0 1 1", "<path transform='rotate(1rad)'/>"),
          "one of its transforms" },
        { SVG("0 0 1 1", "<path style='&st0;'/>"), "entity" },
        { SVG("0 0 1 1", "<svg/>"), "svg inside svg" },
        { SVG("0 0 1 1", "<defs><text>a</text></defs><style> </style>"
                         "<path stroke-dasharray='1' filter='none'/>"
                         "<text display='none'/><desc>&amp;</desc>"),
          NULL },
    };
    for (size_t i = 0; i < sizeof undrawn / sizeof *undrawn; i++) {
        const char *name = NULL;
        CHECK(!svg_text(undrawn[i].text, out, 1, 1));
        for (int k = 0; sw__svg_lack(k); k++)
            if (lacks == 1u << k)
                name = sw__svg_lack(k);
        if (undrawn[i].lack ? !name || strcmp(name, undrawn[i].lack)
                            : lacks != 0) {
            fprintf(stderr, "img-test: %s lacks %x\n", undrawn[i].text, lacks);
            failures++;
        }
    }
}

/* Add text count times. */
static void repeat(struct bytes *b, const char *text, int count) {
    for (int i = 0; i < count; i++)
        add_bytes(b, (void *)(uintptr_t)text, (int)strlen(text));
}

static void test_broken_svg(void) {
    static const char *const many[][3] = {
        { "", "<g>", "" }, /* nested */
        { "", "<path/>", "" },
        { "<path stroke='red' d='M0 0", "q5 5 9 0t-9 0", "'/>" },
        { "<path d='M0 0", "L9 9 1 8 8 0", "'/>" },
        { "<g opacity='.5'>", "<path d='M0 0h9v9'/>", "</g>" },
    };
    static const int counts[] = { 101, 270000, 30000, 70000, 20000 };
    struct bytes b = { 0 };
    uint32_t out[64];
    FILE *f = fopen("picture.svg", "rb");
    unsigned char byte;

    while (f && fread(&byte, 1, 1, f) == 1)
        add_bytes(&b, &byte, 1);
    if (f)
        fclose(f);
    CHECK(b.size && !draw_all(b, out, 8, 8) && !lacks);
    /* The end is the > of </svg>, and a line break. */
    for (size_t size = 0; size < b.size - 2; size++) {
        struct bytes cut = { malloc(size + !size), size };
        memcpy(cut.data, b.data, size);
        CHECK(draw_all(cut, out, 8, 8));
        free(cut.data);
    }
    for (size_t at = 0; at < b.size; at++) {
        static const char other[] = "\0<>\"'/9-e&";
        unsigned char was = b.data[at];
        for (size_t k = 0; k < sizeof other; k++) {
            b.data[at] = (unsigned char)other[k];
            draw_all(b, out, 8, 8);
        }
        b.data[at] = was;
    }
    free(b.data);

    /* Small files that would keep it busy, or fill the memory. */
    for (size_t i = 0; i < sizeof many / sizeof *many; i++) {
        struct bytes large = { 0 };
        repeat(&large, "<svg viewBox='0 0 9 9'>", 1);
        repeat(&large, many[i][0], 1);
        repeat(&large, many[i][1], counts[i]);
        repeat(&large, many[i][2], 1);
        repeat(&large, "</svg>", 1);
        const char *wrong = draw_all(large, out, 8, 8);
        if (!wrong || !strstr(wrong, "too much")) {
            fprintf(stderr, "img-test: %s, many times, is %s\n", many[i][1],
                    wrong ? wrong : "drawn");
            failures++;
        }
        free(large.data);
    }
}

/* Files that once broke it, mostly found by make fuzz, at the size that is
 * drawn there. They may be drawn or not. */
static void test_found(const char *golden_dir) {
    char path[PATH_MAX];
    int count = 0;

    snprintf(path, sizeof path, "%s/../broken", golden_dir);
    DIR *dir = opendir(path);
    for (struct dirent *e; dir && (e = readdir(dir));) {
        static uint32_t out[40 * 31];
        struct bytes b = { 0 };
        unsigned char byte;
        if (*e->d_name == '.')
            continue;
        snprintf(path, sizeof path, "%s/../broken/%s", golden_dir, e->d_name);
        FILE *f = fopen(path, "rb");
        while (f && fread(&byte, 1, 1, f) == 1)
            add_bytes(&b, &byte, 1);
        if (f)
            fclose(f);
        /* A copy, so that reading past its end is noticed. */
        struct bytes exact = { malloc(b.size + !b.size), b.size };
        if (b.size)
            memcpy(exact.data, b.data, b.size);
        draw_all(exact, out, 40, 31);
        free(exact.data);
        free(b.data);
        count += b.size > 0;
    }
    if (dir)
        closedir(dir);
    CHECK(count >= 4);
}

/* Files. */

static void put(const char *path, struct bytes b) {
    FILE *f = fopen(path, "wb");
    if (b.size)
        fwrite(b.data, 1, b.size, f);
    fclose(f);
    free(b.data);
}

static void put_plain(const char *path, int w, int h, uint32_t color,
                      bool jpeg) {
    uint32_t *p = malloc((size_t)w * (size_t)h * sizeof *p);
    for (int i = 0; i < w * h; i++)
        p[i] = color;
    put(path, encode(p, w, h, 4 - jpeg, jpeg));
    free(p);
}

static void put_quarters(const char *path, int w, int h) {
    uint32_t *p = quarters(w, h);
    put(path, encode(p, w, h, 3, false));
    free(p);
}

/* A window of one drawing, kept for several frames. */
struct shown {
    sw_ui ui;
    uint32_t *pixels;
    int w, h;
};

static void show(struct shown *s, const sw_app *app, unsigned scale120,
                 struct ui_shared *shared) {
    CHECK(ui_open(&s->ui, app, shared));
    ui_set_scale(&s->ui, scale120);
    s->w = app->width * (int)scale120 / 120;
    s->h = app->height * (int)scale120 / 120;
    s->pixels = malloc((size_t)s->w * (size_t)s->h * sizeof *s->pixels);
    ui_render_settled(&s->ui, s->pixels, s->w, s->h, NULL);
}

static void again(struct shown *s) {
    ui_render_settled(&s->ui, s->pixels, s->w, s->h, NULL);
}

static uint32_t at(const struct shown *s, int x, int y) {
    return s->pixels[y * s->w + x];
}

static void hide(struct shown *s) {
    ui_free(&s->ui);
    free(s->pixels);
}

struct sizes {
    sw_pointer p[12];
};

static void draw_sizes(sw_ui *ui, void *data) {
    sw_pointer *p = ((struct sizes *)data)->p;
    const sw_style bundle = SW_STYLE(sw_s.w(10), sw_s.object_contain);

    sw_img(ui, "wide.png", sw_s.pointer(&p[0]));
    sw_img(ui, "wide.png", sw_s.w(10), sw_s.pointer(&p[1]));
    sw_img(ui, "wide.png", sw_s.h(10), sw_s.pointer(&p[2]));
    sw_img(ui, "wide.png", bundle, sw_s.h(10), sw_s.pointer(&p[3]));
    sw_img(ui, "huge.png", sw_s.pointer(&p[4]));
    sw_img(ui, "wide.png", sw_s.w_full, sw_s.pointer(&p[5]));
    sw_img(ui, "huge.png", sw_s.max_h(10), sw_s.pointer(&p[6]));
    sw_div(ui, sw_s.grid_cols(2)) {
        sw_img(ui, "wide.png", sw_s.pointer(&p[7]));
        sw_img(ui, "wide.png", sw_s.h(5), sw_s.pointer(&p[8]));
    }
    sw_div(ui, sw_s.flex_row) {
        sw_img(ui, "wide.png", sw_s.flex_1, sw_s.pointer(&p[9]));
        sw_img(ui, "wide.png", sw_s.flex_1);
    }
    sw_div(ui, sw_s.h(20), sw_s.p(2)) {
        sw_img(ui, "wide.png", sw_s.absolute, sw_s.inset(0),
               sw_s.pointer(&p[10]));
    }
    sw_img(ui, "", sw_s.w(6), sw_s.pointer(&p[11]));
}

static void test_layout(void) {
    struct sizes sizes = { 0 };
    static const float expected[][2] = {
        { 60, 20 },  { 40, 40 / 3.0f },   { 120, 40 }, { 40, 40 },
        { 200, 50 }, { 200, 200 / 3.0f }, { 160, 40 }, { 96, 32 },
        { 96, 20 },  { 96, 32 },          { 200, 80 }, { 24, 24 },
    };
    struct shown s;

    show(&s,
         &(sw_app){
             .width = 216, .height = 900, .draw = draw_sizes, .state = &sizes },
         120, NULL);
    CHECK(!s.ui.acted); /* it was settled in one frame */
    again(&s);
    for (size_t i = 0; i < sizeof expected / sizeof *expected; i++) {
        const sw_pointer *p = &sizes.p[i];
        if (fabsf(p->w - expected[i][0]) > 0.01f ||
            fabsf(p->h - expected[i][1]) > 0.01f) {
            fprintf(stderr, "img-test: %zu is %g x %g, expected %g x %g\n", i,
                    (double)p->w, (double)p->h, (double)expected[i][0],
                    (double)expected[i][1]);
            failures++;
        }
    }
    hide(&s);
}

static void draw_fits(sw_ui *ui, void *state) {
    (void)state;
    sw_div(ui, sw_s.gap(0)) {
        sw_img(ui, "tall.png", sw_s.w_px(20), sw_s.h_px(20));
        sw_img(ui, "tall.png", sw_s.w_px(20), sw_s.h_px(20),
               sw_s.object_contain);
        sw_img(ui, "tall.png", sw_s.w_px(20), sw_s.h_px(20),
               sw_s.object_contain, sw_s.bg.error);
        sw_img(ui, "glass.png", sw_s.w_px(20), sw_s.h_px(20), sw_s.rounded.lg);
        sw_img(ui, "none.png", sw_s.w_px(20), sw_s.h_px(20));
        sw_img(ui, "blue.jpg", sw_s.w_px(20), sw_s.h_px(20));
    }
}

static void test_fitting(void) {
    struct shown s;
    sw_app app = { .width = 20,
                   .height = 120,
                   .theme = "dark",
                   .style = sw_s.p(0),
                   .draw = draw_fits };
    const uint32_t *colors = sw_theme_find("dark")->colors;

    show(&s, &app, 120, NULL);
    /* tall.png is quarters of 20 x 40. Cover shows its middle. */
    CHECK(at(&s, 0, 0) == 0xffff0000 && at(&s, 19, 0) == 0xff00ff00);
    CHECK(at(&s, 0, 9) == 0xffff0000 && at(&s, 0, 10) == 0xff0000ff);
    /* Contain is 10 wide, with the window or a colour beside it. */
    CHECK(at(&s, 4, 20) == colors[SW_BASE_100]);
    CHECK(at(&s, 5, 20) == 0xffff0000 && at(&s, 14, 39) == 0xffffffff);
    CHECK(at(&s, 15, 39) == colors[SW_BASE_100]);
    CHECK(at(&s, 4, 40) == colors[SW_ERROR] && at(&s, 5, 40) == 0xffff0000);
    /* Half clear red over the window, with round corners. */
    CHECK(
        near(at(&s, 10, 70), sw_mix(colors[SW_BASE_100], 0xffff0000, 0.5f), 2));
    CHECK(at(&s, 0, 60) == colors[SW_BASE_100]);
    CHECK(near(at(&s, 0, 70), at(&s, 10, 70), 0));
    CHECK(at(&s, 10, 90) == colors[SW_BASE_300]);
    CHECK(near(at(&s, 10, 110), 0xff0000ff, 4));
    hide(&s);
}

static void draw_exact(sw_ui *ui, void *state) {
    (void)state;
    sw_img(ui, "exact.png", sw_s.w_px(10), sw_s.h_px(10));
}

/* At 1.5 the picture's own 15 pixels are used, not 10 made larger. */
static void test_fraction(void) {
    uint32_t p[225];
    for (int i = 0; i < 225; i++)
        p[i] = 0xff000000 | (uint32_t)i * 65793;
    put("exact.png", encode(p, 15, 15, 3, false));
    struct shown s;
    show(
        &s,
        &(sw_app){
            .width = 10, .height = 10, .style = sw_s.p(0), .draw = draw_exact },
        180, NULL);
    CHECK(s.w == 15 && !memcmp(s.pixels, p, sizeof p));
    hide(&s);
}

/* What has been printed since the last call, in lines. */
static int errors = -1, real_errors;
static int lines(void) {
    char text[4096];
    int count = 0;
    fflush(stderr);
    lseek(errors, 0, SEEK_SET);
    ssize_t n = read(errors, text, sizeof text);
    for (ssize_t i = 0; i < n; i++)
        count += text[i] == '\n';
    if (ftruncate(errors, 0) < 0 || lseek(errors, 0, SEEK_SET) < 0)
        failures++;
    return count;
}

static void draw_one(sw_ui *ui, void *state) {
    (void)state;
    sw_img(ui, "one.png", sw_s.w_px(10), sw_s.h_px(10));
    sw_img(ui, "one.png", sw_s.w_px(20), sw_s.h_px(10));
}

static void test_changes(void) {
    sw_app app = {
        .width = 20, .height = 28, .style = sw_s.p(0), .draw = draw_one
    };
    struct shown s;
    struct bytes broken = { 0 };

    errors = open("errors", O_RDWR | O_CREAT | O_TRUNC | O_APPEND, 0600);
    real_errors = dup(2);
    dup2(errors, 2);
    unlink("one.png");
    show(&s, &app, 120, NULL);
    int first = 0, more = 0, better, worse;
    first = lines();
    for (int i = 0; i < 5; i++)
        again(&s);
    more = lines();
    put_plain("one.png", 9, 9, 0xff00ff00, false);
    again(&s);
    bool green = at(&s, 5, 5) == 0xff00ff00;
    put_plain("one.png", 8, 9, 0xffff0000, false);
    again(&s);
    bool red = at(&s, 5, 5) == 0xffff0000;
    better = lines();
    /* Its size is fine, but the rest isn't. */
    uint32_t p[64] = { 0 };
    broken = encode(p, 8, 8, 4, false);
    memset(broken.data + 41, 0x55, broken.size - 41 - 12);
    put("one.png", broken);
    again(&s);
    again(&s);
    worse = lines();
    bool quiet = at(&s, 5, 5) == s.ui.theme->colors[SW_BASE_300];
    mkdir("folder", 0700);
    mkfifo("pipe", 0600);
    hide(&s);
    dup2(real_errors, 2);
    CHECK(first == 1);
    CHECK(more == 0);
    CHECK(green && red && better == 0);
    CHECK(worse == 1 && quiet);
}

static void draw_odd(sw_ui *ui, void *state) {
    (void)state;
    sw_img(ui, "folder");
    sw_img(ui, "pipe");
    sw_img(ui, "empty");
    sw_img(ui, "");
}

static void test_odd_files(void) {
    struct shown s;
    put("empty", (struct bytes){ 0 });
    dup2(errors, 2);
    show(&s, &(sw_app){ .width = 100, .height = 400, .draw = draw_odd }, 120,
         NULL);
    int count = lines();
    hide(&s);
    dup2(real_errors, 2);
    CHECK(count == 3); /* none for "" */
}

/* By what is in it, not by its name. One line for what isn't drawn, however
 * many sizes there are of it. */
static void draw_lacking(sw_ui *ui, void *state) {
    (void)state;
    sw_img(ui, "lacking.png", sw_s.w_px(10));
    sw_img(ui, "lacking.png", sw_s.w_px(20));
}

static void test_lacking(void) {
    struct shown s;
    struct bytes b = { 0 };
    repeat(&b, SVG("0 0 2 1", "<path fill='lime' d='M0 0h2v1H0'/><text/>"), 1);
    put("lacking.png", b);
    dup2(errors, 2);
    show(&s,
         &(sw_app){ .width = 20,
                    .height = 23,
                    .style = sw_s.p(0),
                    .draw = draw_lacking },
         120, NULL);
    again(&s);
    int count = lines();
    dup2(real_errors, 2);
    CHECK(count == 1);
    CHECK(at(&s, 9, 4) == 0xff00ff00 && at(&s, 11, 4) != 0xff00ff00);
    CHECK(at(&s, 19, 22) == 0xff00ff00);
    hide(&s);
}

/* On a thread, with the event loop of an app that has no window. */

struct album {
    const char *path;
    int width;
    bool hide, cached;
    int below; /* how far down */
};

static void draw_album(sw_ui *ui, void *data) {
    struct album *a = data;
    if (a->hide)
        return;
    sw_div(ui, sw_s.h_px(40), sw_s.overflow_y_auto,
           a->cached ? sw_s.cache(1) : sw_s.gap(0)) {
        if (a->below)
            sw_space(ui, 10, a->below);
        sw_img(ui, a->path, sw_s.w_px(a->width ? a->width : 30), sw_s.h_px(30));
    }
}

static int wake[2];

/* Run the loop until it asks for a frame, or for limit ms. */
static bool wait_for(struct app_run *run, int limit) {
    int64_t end = io_now() + limit;
    bool ready;
    while (io_now() < end) {
        CHECK(io_wait(&run->loop, wake[0], end - io_now(), &ready) == 0);
        if (io_dispatch(&run->loop))
            return true;
    }
    return false;
}

static int also_ran, also_closed;
static void also(sw_ui *ui, bool closing) {
    (void)ui;
    also_ran++;
    also_closed += closing;
}

/* The bytes of all its pictures. */
static size_t kept(const sw_ui *ui) {
    size_t bytes = 0;
    for (struct img_file *f = ui->images->files; f; f = f->next)
        for (struct img_copy *c = f->copies; c; c = c->next)
            bytes += c->state == IMG_READY ? img_bytes(c) : 0;
    return bytes;
}

static void test_thread(void) {
    struct app_run *run = calloc(1, sizeof *run);
    struct album album = { .path = "large.jpg" };
    sw_app app = { .width = 40,
                   .height = 40,
                   .style = sw_s.p(0),
                   .theme = "dark",
                   .state = &album,
                   .draw = draw_album };
    run->app = &app;
    run->io = (sw_io){ .loop = &run->loop, .state = run };
    run->shared.app = run;
    run->shared.system.fd = -1;
    if (io_loop_open(&run->loop) < 0) {
        printf("img-test: no io_uring, so not testing the thread\n");
        free(run);
        return;
    }
    CHECK(pipe(wake) == 0);
    sw_ui *ui = &run->window.ui;
    uint32_t pixels[1600];
    const uint32_t *colors = sw_theme_find("dark")->colors;
    struct frame_cache cache = { 0 };
    CHECK(ui_open(ui, &app, &run->shared));
    ui->update_surfaces = also;

#define FRAME() ui_render_settled(ui, pixels, 40, 40, &cache)
    int64_t start = io_now();
    FRAME();
    CHECK(io_now() - start < 200);
    CHECK(pixels[15 * 40 + 15] == colors[SW_BASE_300]);
    CHECK(also_ran == 1);
    CHECK(wait_for(run, 20000));
    FRAME();
    CHECK(near(pixels[15 * 40 + 15], 0xff2040c0, 4));
    CHECK(kept(ui) == 30 * 30 * 4);
    CHECK(!wait_for(run, 20)); /* nothing more to do */

    /* At another size, the one it has until that is ready. */
    album.width = 36;
    FRAME();
    CHECK(near(pixels[15 * 40 + 34], 0xff2040c0, 4));
    CHECK(wait_for(run, 20000));
    FRAME();
    CHECK(kept(ui) == 30 * 30 * 4 + 36 * 30 * 4);
    /* The first isn't shown any more, so it goes. */
    wait_for(run, IMG_KEEP * 3);
    CHECK(kept(ui) == 36 * 30 * 4);
    album.hide = true;
    FRAME();
    wait_for(run, IMG_KEEP * 3);
    CHECK(kept(ui) == 0);

    /* Out of sight, it isn't read. */
    album = (struct album){ .path = "large.jpg", .below = 100 };
    FRAME();
    CHECK(!wait_for(run, 50) && kept(ui) == 0);

    /* In a cached div, whose version stays the same. */
    album = (struct album){ .path = "wide.png", .cached = true };
    FRAME();
    CHECK(pixels[15 * 40 + 1] == colors[SW_BASE_300]);
    CHECK(wait_for(run, 20000));
    FRAME();
    CHECK(pixels[1 * 40 + 1] == 0xffff0000);

    /* Closing while it is being read, first as when a window is closed and
     * opened again, then with the loop gone, as at the end. */
    album = (struct album){ .path = "large.jpg" };
    FRAME();
    ui->update_surfaces(ui, true);
    CHECK(!ui->images && !ui->update_surfaces && also_closed == 1);
    FRAME();
    io_loop_close(&run->loop);
#undef FRAME
    ui_free(ui);
    free(cache.nodes);
    system_theme_close(&run->shared.system);
    close(wake[0]);
    close(wake[1]);
    free(run);
}

/* Pictures. */
static void draw_svg_golden(sw_ui *ui, void *state) {
    (void)state;
    sw_div(ui, sw_s.flex_row, sw_s.items.end) {
        sw_img(ui, drawing, sw_s.w(4));
        sw_img(ui, drawing, sw_s.w(8));
        sw_img(ui, drawing, sw_s.w(24), sw_s.bg.base_200, sw_s.rounded.lg);
        sw_img(ui, drawing, sw_s.w(24), sw_s.h(12));
    }
}

static void draw_golden(sw_ui *ui, void *state) {
    (void)state;
    sw_div(ui, sw_s.flex_row) {
        sw_img(ui, "ball.png", sw_s.w(16));
        sw_img(ui, "ball.png", sw_s.w(16), sw_s.h(16), sw_s.rounded.full,
               sw_s.bg.primary);
        sw_img(ui, "ball.png", sw_s.w(16), sw_s.h(16), sw_s.object_contain,
               sw_s.rounded.lg, sw_s.bg.base_200);
        sw_img(ui, "none.png", sw_s.w(16), sw_s.h(16), sw_s.rounded.xl);
    }
    sw_img(ui, embedded, sw_s.w_full, sw_s.rounded.lg);
}

static void put_ball(void) {
    enum { W = 300, H = 200 };
    uint32_t *p = malloc(W * H * sizeof *p);
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            int dx = x - W / 2, dy = y - H / 2;
            int d = dx * dx + dy * dy;
            uint32_t red = (uint32_t)x * 255 / W, green = (uint32_t)y * 255 / H;
            uint32_t a = d < 6400 ? 255 : d < 9600 ? 128 : (x / 10 % 3) * 40;
            p[y * W + x] = a << 24 | red << 16 | green << 8 | 0x60;
        }
    put("ball.png", encode(p, W, H, 4, false));
    free(p);
}

int main(int argc, char **argv) {
    if (argc != 3) {
        fprintf(stderr, "usage: %s GOLDEN_DIR OUT_DIR\n", argv[0]);
        return 2;
    }
    char *golden_dir = realpath(argv[1], NULL);
    char *out_dir = realpath(argv[2], NULL);
    char dir[] = "/tmp/swan-img-test.XXXXXX", command[64];
    unsetenv("SWAN_THEME");
    unsetenv("SWAN_SHOT");
    setenv("HOME", "/nonexistent", 1);
    unsetenv("XDG_STATE_HOME");
    unsetenv("XDG_CONFIG_HOME");
    if (!golden_dir || !out_dir || !mkdtemp(dir) || chdir(dir) < 0) {
        perror("img-test");
        return 2;
    }
    put_quarters("wide.png", 60, 20);
    put_quarters("huge.png", 800, 200);
    put_quarters("tall.png", 20, 40);
    put_plain("glass.png", 8, 8, 0x80ff0000, false);
    put_plain("blue.jpg", 8, 8, 0xff0000ff, true);
    put_plain("large.jpg", 1600, 1200, 0xff2040c0, true);
    put_ball();
    struct bytes svg = { 0 };
    add_bytes(&svg, (void *)(uintptr_t)drawing.data,
              (int)(drawing.end - drawing.data));
    put("picture.svg", svg);

    test_scaling();
    test_turned();
    test_broken();
    test_svg();
    test_broken_svg();
    test_found(golden_dir);
    test_layout();
    test_changes();
    test_odd_files();
    test_lacking();
    dup2(errors, 2);
    test_fitting(); /* one is missing */
    CHECK(lines() == 1);
    dup2(real_errors, 2);
    test_fraction();
    test_thread();

    struct shown s;
    sw_app app = {
        .width = 304, .height = 264, .theme = "dark", .draw = draw_golden
    };
    show(&s, &app, 180, NULL);
    failures += golden(s.pixels, s.w, s.h, "images-1.5x", golden_dir, out_dir);
    hide(&s);
    app = (sw_app){
        .width = 280, .height = 112, .theme = "dark", .draw = draw_svg_golden
    };
    show(&s, &app, 180, NULL);
    failures +=
        golden(s.pixels, s.w, s.h, "images-svg-1.5x", golden_dir, out_dir);
    hide(&s);

    free(golden_dir);
    free(out_dir);
    snprintf(command, sizeof command, "rm -rf %s", dir);
    if (chdir("/") < 0 || system(command))
        failures++;
    if (failures) {
        fprintf(stderr, "img-test: %d failure(s)\n", failures);
        return 1;
    }
    printf("img-test: ok\n");
    return 0;
}
