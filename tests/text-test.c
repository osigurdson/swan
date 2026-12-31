/* Canvas and text tests. No compositor: draw into memory, check pixels, and
 * compare whole images against tests/golden. SWAN_UPDATE_GOLDEN=1 rewrites
 * the golden images instead of comparing. */
#include "canvas.h"
#include "font-default.h"
#include "stb_image.h"
#include "stb_image_write.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;

#define CHECK(condition)                                                       \
    do {                                                                       \
        if (!(condition)) {                                                    \
            fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__,   \
                    #condition);                                               \
            failures++;                                                        \
        }                                                                      \
    } while (0)

static void test_utf8(void) {
    const char *text = "a\xc3\xa9\xef\x84\x91";
    CHECK(utf8_next(&text) == 'a');
    CHECK(utf8_next(&text) == 0xe9);   /* é */
    CHECK(utf8_next(&text) == 0xf111); /* a Nerd Font circle */
    CHECK(utf8_next(&text) == 0);

    const char *bad = "\xff"
                      "b";
    CHECK(utf8_next(&bad) == 0xfffd);
    CHECK(utf8_next(&bad) == 'b');

    const char *truncated = "\xe2\x82";
    CHECK(utf8_next(&truncated) == 0xfffd);

    const char *overlong = "\xe0\x80\xaf";
    CHECK(utf8_next(&overlong) == 0xfffd);
}

static void test_fill(void) {
    uint32_t pixels[4 * 4];
    struct canvas canvas = { .pixels = pixels, .width = 4, .height = 4 };

    canvas_clear(&canvas, 0xff000000);
    /* Clipped at the edges: only the bottom-right 2 x 2 is filled. */
    canvas_fill(&canvas, (struct rect){ 2, 2, 10, 10 }, 0xffffffff);
    CHECK(pixels[0] == 0xff000000);
    CHECK(pixels[2 * 4 + 2] == 0xffffffff);
    CHECK(pixels[3 * 4 + 3] == 0xffffffff);
    CHECK(pixels[1 * 4 + 3] == 0xff000000);

    /* Half-transparent white over black is mid grey. */
    canvas_fill(&canvas, (struct rect){ 0, 0, 1, 1 }, 0x80ffffff);
    CHECK(pixels[0] == 0xff808080);

    /* Fully off-canvas does nothing. */
    canvas_fill(&canvas, (struct rect){ -5, -5, 3, 3 }, 0xffff0000);
    CHECK(pixels[0] == 0xff808080);
}

static void test_text_width(struct tiny_font *font) {
    int advance = tiny_font_metrics(font).advance;

    CHECK(advance > 0);
    CHECK(canvas_text_width(font, "") == 0);
    CHECK(canvas_text_width(font, "hello") == 5 * advance);
    CHECK(canvas_text_width(font, "\xc3\xa9") == advance);
}

/* Compare against tests/golden/NAME.png, or rewrite it. The actual image is
 * always written to OUT_DIR/NAME.png for a look. */
static void golden(const struct canvas *canvas, const char *name,
                   const char *golden_dir, const char *out_dir) {
    size_t count = (size_t)canvas->width * canvas->height;
    unsigned char *rgba = malloc(count * 4);
    char golden_path[512], out_path[512];

    for (size_t i = 0; i < count; i++) {
        uint32_t p = canvas->pixels[i];
        rgba[i * 4 + 0] = (p >> 16) & 0xff;
        rgba[i * 4 + 1] = (p >> 8) & 0xff;
        rgba[i * 4 + 2] = p & 0xff;
        rgba[i * 4 + 3] = p >> 24;
    }
    snprintf(golden_path, sizeof golden_path, "%s/%s.png", golden_dir, name);
    snprintf(out_path, sizeof out_path, "%s/%s.png", out_dir, name);
    stbi_write_png(out_path, canvas->width, canvas->height, 4, rgba,
                   canvas->width * 4);

    if (getenv("SWAN_UPDATE_GOLDEN")) {
        stbi_write_png(golden_path, canvas->width, canvas->height, 4, rgba,
                       canvas->width * 4);
        printf("wrote %s\n", golden_path);
        free(rgba);
        return;
    }

    int width, height, channels;
    unsigned char *expected =
        stbi_load(golden_path, &width, &height, &channels, 4);
    if (!expected) {
        fprintf(stderr, "%s: missing; run `make golden` to create it\n",
                golden_path);
        failures++;
    } else if (width != canvas->width || height != canvas->height) {
        fprintf(stderr, "%s: size %dx%d, expected %dx%d\n", golden_path, width,
                height, canvas->width, canvas->height);
        failures++;
    } else {
        size_t differ = 0;
        for (size_t i = 0; i < count * 4; i++) {
            differ += expected[i] != rgba[i];
        }
        if (differ) {
            fprintf(stderr,
                    "%s: %zu bytes differ; see %s, and run `make golden` if "
                    "the change is intended\n",
                    golden_path, differ, out_path);
            failures++;
        }
    }
    stbi_image_free(expected);
    free(rgba);
}

/* A sentence with most of the letters of each language the font is for. */
static const char *const languages[] = {
    "Příliš žluťoučký kůň úpěl ďábelské ódy ŇŘŠŤŮÝŽ", /* Czech */
    "Zażółć gęślą jaźń ŁŚŹ",                          /* Polish */
    "Vypätá dcéra grófa s ŕĺôľ",                      /* Slovak */
    "Árvíztűrő tükörfúrógép",                         /* Hungarian */
    "Falsches Üben von Xylophonmusik quält jeden größeren Zwerg ẞ",
    "Dès Noël où un zéphyr haï me vêt de glaçons œuf ÿ",     /* French */
    "El pingüino ¿Wenceslao? ¡Ñandú!",                       /* Spanish */
    "À noite, vovô Kowalsky vê o ímã cair no pé, bênção",    /* Portuguese */
    "Høj bly gom vandt fræk sexquiz på wc",                  /* Danish */
    "Sævör grét áðan því úlpan var ónýt",                    /* Icelandic */
    "Pijamalı hasta yağız şoföre çabucak güvendi İ",         /* Turkish */
    "Gheorghe, obezul, a reușit să obțină jucându-se",       /* Romanian */
    "Įlinkdama fechtuotojo špaga sublykčiojusi ėųū",         /* Lithuanian */
    "Ξεσκεπάζω την ψυχοφθόρα βδελυγμία ΐΰς",                 /* Greek */
    "Съешь же ещё этих мягких французских булок",            /* Russian */
    "Чуєш їх, доцю, га? Кумедна ж ти, прощайся без ґольфів", /* Ukrainian */
    "Љубазни фењерџија чађавог лица ђћ",                     /* Serbian */
    "Do bạch kim rất quý nên sẽ dùng để lắp vô xương ừởẵ",   /* Vietnamese */
    "“Curly” ‘quotes’ – € ₴ ₽ ₫ … ← ↑ → ↓ · × °",
    "√2 ≈ 1.41 ≠ ∞, −3 ≤ x ≥ 5÷2, 10⁰¹²³⁴⁵⁶⁷⁸⁹",
};
#define LANGUAGES (int)(sizeof languages / sizeof *languages)

static void test_languages(struct tiny_font *font, const char *golden_dir,
                           const char *out_dir) {
    enum { W = 600, LINE = 22, H = 10 + LANGUAGES * LINE };
    uint32_t *pixels = malloc(sizeof *pixels * W * H);
    struct canvas canvas = { .pixels = pixels, .width = W, .height = H };
    CHECK(tiny_font_set_size(font, 16 * 64));
    const struct tiny_glyph *missing;

    canvas_clear(&canvas, 0xff1e1e22);
    for (int i = 0; i < LANGUAGES; i++) {
        const char *text = languages[i];
        uint32_t c;
        while ((c = utf8_next(&text))) {
            /* A character the font lacks gets the same drawing. */
            missing = tiny_font_glyph(font, 0xfffd, false);
            if (tiny_font_glyph(font, c, false) == missing) {
                fprintf(stderr, "no U+%04X, in: %s\n", (unsigned)c,
                        languages[i]);
                failures++;
            }
        }
        canvas_text(&canvas, font, 8, 21 + i * LINE, languages[i], false,
                    0xffe4e4e8);
    }
    golden(&canvas, "languages", golden_dir, out_dir);
    free(pixels);
    CHECK(tiny_font_set_size(font, 14 * 64));
}

/* The lines text breaks into, joined with |. */
static const char *broken(struct tiny_font *font, const char *text, int chars,
                          int tab) {
    static char out[256];
    int advance = tiny_font_metrics(font).advance;
    size_t used = 0;

    while (text) {
        struct text_line line =
            canvas_next_line(font, &text, chars * advance, tab);
        size_t n = (size_t)(line.end - line.start);
        memcpy(out + used, line.start, n);
        out[used += n] = 0;
        if (!memchr(line.start, '\t', n))
            CHECK(canvas_text_width(font, out + used - n) == line.width);
        if (text)
            out[used++] = '|';
    }
    out[used] = 0;
    return out;
}

static void test_lines(struct tiny_font *font) {
    const struct {
        const char *text;
        int chars;
        const char *lines;
    } cases[] = {
        { "", 5, "" },
        { "one", 5, "one" },
        { "one two six", 7, "one two|six" },
        { "one two six", 6, "one|two|six" },
        { "one   two", 4, "one|two" },   /* a break takes the spaces */
        { "one   two", 9, "one   two" }, /* others are kept */
        { "one   ", 3, "one   " },
        { "  one", 5, "  one" },
        { "a longword b", 4, "a|longword|b" }, /* never inside a word */
        { "a longword b", 0, "a|longword|b" },
        { "well-known", 6, "well-|known" },
        { "well-known", 4, "well-|known" },
        { "at -5 or 1-2", 4, "at|-5|or|1-2" },
        { "one\ntwo six", 7, "one|two six" },
        { "one\n\ntwo\n", 7, "one||two" },
        { "h\u00e9llo w\u00f6rld", 5, "h\u00e9llo|w\u00f6rld" },
    };
    for (size_t i = 0; i < sizeof cases / sizeof *cases; i++) {
        const char *lines = broken(font, cases[i].text, cases[i].chars, 0);
        if (strcmp(lines, cases[i].lines)) {
            fprintf(stderr, "\"%s\" in %d: %s\n", cases[i].text, cases[i].chars,
                    lines);
            CHECK(!"text breaks where it should");
        }
    }
    /* While it is edited, long words break and a last line may be empty. */
    CHECK(!strcmp(broken(font, "a longword b", 4, 8), "a|long|word|b"));
    CHECK(!strcmp(broken(font, "one\ntwo\n", 9, 8), "one|two|"));
    CHECK(!strcmp(broken(font, "", 9, 8), ""));
    CHECK(!strcmp(broken(font, "ab", 0, 8), "a|b"));
    /* A tab reaches to the next stop, and is a place to break. */
    CHECK(!strcmp(broken(font, "a\tb c", 6, 4), "a\tb|c"));
    CHECK(!strcmp(broken(font, "a\tb", 4, 4), "a|b"));
    CHECK(canvas_next_column('\t', 5, 4) == 8);
    CHECK(canvas_next_column('\t', 4, 4) == 8);
    CHECK(canvas_next_column('a', 4, 4) == 5);
}

/* A damaged font is refused, or drawn without reading outside it. */
static void test_damaged_font(void) {
    unsigned char *copy = malloc(font_default_size);
    uint32_t random = 1;
    int refused = 0;
    for (int i = 0; i < 300; i++) {
        memcpy(copy, font_default_data, font_default_size);
        for (int j = 0; j < 3; j++) {
            random = random * 1664525 + 1013904223;
            /* Half of them in the header and the records. */
            size_t in = j || i % 2 ? font_default_size : 5000;
            copy[(random >> 8) % in] ^= 1 << (random >> 29);
        }
        struct tiny_font *font = tiny_font_open(copy, font_default_size);
        if (!font) {
            refused++;
            continue;
        }
        tiny_font_set_size(font, 20 * 64);
        for (uint32_t c = 32; c < 0x500; c++)
            tiny_font_glyph(font, c, c % 2);
        tiny_font_close(font);
    }
    CHECK(refused > 100);
    free(copy);
    /* Cut short. */
    for (size_t size = 0; size < 200; size++)
        CHECK(!tiny_font_open(font_default_data, size));
}

static void test_scale(void) {
    CHECK(scale_length(8, 120) == 8);
    CHECK(scale_length(8, 180) == 12);
    CHECK(scale_length(1, 180) == 2); /* 1.5 rounds up */
    CHECK(scale_length(3, 180) == 5);
    CHECK(scale_length(-3, 180) == -5);
    CHECK(scale_length(10, 150) == 13); /* 1.25x: 12.5 rounds up */

    /* Rects that touch in logical pixels still touch after scaling, with
     * no gap or overlap, even when an edge lands on half a pixel. */
    struct rect a = scale_rect((struct rect){ 0, 0, 3, 1 }, 180);
    struct rect b = scale_rect((struct rect){ 3, 0, 3, 1 }, 180);
    CHECK(a.x + a.w == b.x);
    CHECK(a.w + b.w == scale_length(6, 180));
}

static void test_outline(void) {
    uint32_t pixels[8 * 8];
    struct canvas canvas = { .pixels = pixels, .width = 8, .height = 8 };

    canvas_clear(&canvas, 0xff000000);
    canvas_outline(&canvas, (struct rect){ 0, 0, 8, 8 }, 2, 0xffffffff);
    CHECK(pixels[0] == 0xffffffff);
    CHECK(pixels[1 * 8 + 1] == 0xffffffff); /* inside the 2 px border */
    CHECK(pixels[2 * 8 + 2] == 0xff000000); /* the hole */
    CHECK(pixels[7 * 8 + 6] == 0xffffffff);
}

/* The bulk path must match painting each pixel, including when the
 * visible part starts partway into a source row. */
static void test_blit(void) {
    uint32_t src[12 * 9], expected[10 * 10], actual[10 * 10];
    for (unsigned i = 0; i < 12 * 9; i++)
        src[i] = i % 3 == 0 ? 0xff000000u | i : i * 0x2197385u;
    for (int mode = 0; mode < 4; mode++) {
        struct canvas c = {
            .pixels = expected,
            .width = 10,
            .height = 10,
            .limited = mode & 1,
            .limit = { 2, 4, 6, 5 },
            .clipped = mode >= 2,
            .clip = { 1, 2, 8, 7 },
            .clip_corners = canvas_corners(3),
        };
        for (int i = 0; i < 100; i++)
            expected[i] = actual[i] = 0xff304050;
        for (int y = 0; y < 9; y++)
            for (int x = 0; x < 12; x++)
                canvas_fill(&c, (struct rect){ x - 2, y + 2, 1, 1 },
                            src[12 * y + x]);
        c.pixels = actual;
        canvas_blit(&c, (struct rect){ -2, 2, 12, 9 }, src);
        canvas_blit(&c, (struct rect){ -20, 0, 12, 9 }, src);
        CHECK(!memcmp(actual, expected, sizeof actual));
    }
}

static void test_rounded_and_clip(void) {
    uint32_t pixels[20 * 10];
    struct canvas canvas = { .pixels = pixels, .width = 20, .height = 10 };

    /* A pill: the corners stay background, the middle is filled, and the
     * curved edge is partly covered (antialiased). */
    canvas_clear(&canvas, 0xff000000);
    canvas_fill_rounded(&canvas, (struct rect){ 0, 0, 20, 10 }, 100,
                        0xffffffff);
    CHECK(pixels[0] == 0xff000000);
    CHECK(pixels[5 * 20 + 10] == 0xffffffff);
    uint32_t edge = pixels[2 * 20 + 0]; /* centre 5.15 px from the arc centre */
    CHECK(edge != 0xff000000 && edge != 0xffffffff);

    /* A square fill clipped to the same pill keeps the pill's shape. */
    canvas_clear(&canvas, 0xff000000);
    canvas.clipped = true;
    canvas.clip = (struct rect){ 0, 0, 20, 10 };
    canvas.clip_corners = canvas_corners(5);
    canvas_fill(&canvas, (struct rect){ 0, 5, 20, 5 }, 0xffffffff);
    canvas.clipped = false;
    CHECK(pixels[9 * 20 + 0] == 0xff000000);  /* bottom-left corner cut */
    CHECK(pixels[9 * 20 + 10] == 0xffffffff); /* bottom middle filled */
    CHECK(pixels[2 * 20 + 10] == 0xff000000); /* above the fill */
}

/* The clock pill from examples/battery.c: translucent, fully rounded, filled
 * from the bottom inside a clip, with text on top. */
static void test_pill(struct tiny_font *font, unsigned scale120,
                      const char *name, const char *golden_dir,
                      const char *out_dir) {
    int width = scale_length(80, scale120);
    int height = scale_length(40, scale120);
    uint32_t *pixels = malloc(sizeof *pixels * (size_t)width * height);
    struct canvas canvas = {
        .pixels = pixels,
        .width = width,
        .height = height,
    };
    struct rect pill = scale_rect((struct rect){ 8, 6, 64, 28 }, scale120);

    CHECK(tiny_font_set_size(font, 14 * 64 * scale120 / 120));
    struct tiny_font_metrics m = tiny_font_metrics(font);
    canvas_clear(&canvas, 0xff1e1e22);
    canvas_fill_rounded(&canvas, pill, pill.h / 2.0f, 0xb22c2c32);
    canvas.clipped = true;
    canvas.clip = pill;
    canvas.clip_corners = canvas_corners(pill.h / 2.0f);
    int level = pill.h * 40 / 100;
    canvas_fill(&canvas,
                (struct rect){ pill.x, pill.y + pill.h - level, pill.w, level },
                0xb2c8b42d);
    canvas.clipped = false;
    int text_width = canvas_text_width(font, "12:34");
    canvas_text(&canvas, font, pill.x + (pill.w - text_width) / 2,
                pill.y + (pill.h - (m.ascender - m.descender)) / 2 + m.ascender,
                "12:34", false, 0xfffafafa);

    golden(&canvas, name, golden_dir, out_dir);
    free(pixels);
}

/* A label and a labelled button, laid out the way swan.c does it: positions
 * and sizes in logical pixels, drawn at scale120 / 120. */
static void test_label_and_button(struct tiny_font *font, unsigned scale120,
                                  const char *name, const char *golden_dir,
                                  const char *out_dir) {
    int width = scale_length(240, scale120);
    int height = scale_length(48, scale120);
    uint32_t *pixels = malloc(sizeof *pixels * (size_t)width * height);
    struct canvas canvas = {
        .pixels = pixels,
        .width = width,
        .height = height,
    };
    const char *label = "hello \xef\x84\x91";

    CHECK(tiny_font_set_size(font, 14 * 64 * scale120 / 120));
    struct tiny_font_metrics m = tiny_font_metrics(font);
    canvas_clear(&canvas, 0xff1e1e22);

    /* Label: logical (8, 8), 32 high. */
    struct rect row = scale_rect((struct rect){ 8, 8, 0, 32 }, scale120);
    int baseline =
        row.y + (row.h - (m.ascender - m.descender)) / 2 + m.ascender;
    canvas_text(&canvas, font, row.x, baseline, label, false, 0xffe0e2e8);

    /* Button: logical x 120, as wide as its text plus 12 each side. */
    int text_width = canvas_text_width(font, "Toggle");
    int text_logical = (text_width * 120 + (int)scale120 - 1) / (int)scale120;
    struct rect button =
        scale_rect((struct rect){ 120, 8, text_logical + 24, 32 }, scale120);
    canvas_fill(&canvas, button, 0xff3a3a44);
    canvas_outline(&canvas, button, scale_length(1, scale120), 0xff6a6a7a);
    canvas_text(&canvas, font, button.x + (button.w - text_width) / 2, baseline,
                "Toggle", false, 0xffe0e2e8);

    /* Some text was drawn: the label area isn't all background. */
    size_t lit = 0;
    int label_width = canvas_text_width(font, label);
    for (int y = row.y; y < row.y + row.h; y++) {
        for (int x = row.x; x < row.x + label_width; x++) {
            lit += pixels[y * width + x] != 0xff1e1e22;
        }
    }
    CHECK(lit > 50);

    golden(&canvas, name, golden_dir, out_dir);
    free(pixels);
}

int main(int argc, char **argv) {
    if (argc != 3) {
        fprintf(stderr, "usage: %s GOLDEN_DIR OUT_DIR\n", argv[0]);
        return 2;
    }

    struct tiny_font *font =
        tiny_font_open(font_default_data, font_default_size);
    CHECK(font);
    if (!font) {
        return 1;
    }
    CHECK(tiny_font_set_size(font, 14 * 64));

    /* Corrupt data is refused, not trusted. */
    unsigned char broken[64] = "TVF3";
    CHECK(!tiny_font_open(broken, sizeof broken));
    CHECK(!tiny_font_open(NULL, 0));

    test_lines(font);
    test_damaged_font();
    test_languages(font, argv[1], argv[2]);

    test_utf8();
    test_fill();
    test_text_width(font);
    test_scale();
    test_outline();
    test_blit();
    test_rounded_and_clip();
    test_label_and_button(font, 120, "label-and-button", argv[1], argv[2]);
    test_label_and_button(font, 180, "label-and-button-1.5x", argv[1], argv[2]);

    test_pill(font, 120, "pill", argv[1], argv[2]);
    test_pill(font, 180, "pill-1.5x", argv[1], argv[2]);

    tiny_font_close(font);
    if (failures) {
        fprintf(stderr, "text-test: %d failure(s)\n", failures);
        return 1;
    }
    printf("text-test: ok\n");
    return 0;
}
