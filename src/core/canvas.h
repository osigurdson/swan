/* Internal: drawing into ARGB8888 pixels, and text with tiny-font. No Wayland
 * here, so tests can draw into plain memory. */
#ifndef SWAN_CANVAS_H
#define SWAN_CANVAS_H

#include "tiny-font.h"
#include <stdbool.h>
#include <stdint.h>

/* Every app has the code for transparent windows and few use it, so make it
 * small rather than fast. */
#define SMALL __attribute__((cold))

/* Premultiplied ARGB8888, as wl_shm expects; stride is width * 4. */
struct rect {
    int x, y, w, h;
};

/* How round each corner is, in pixels. */
enum { TOP_LEFT, TOP_RIGHT, BOTTOM_RIGHT, BOTTOM_LEFT };
struct corners {
    float at[4];
};

struct canvas {
    uint32_t *pixels;
    int width, height;
    bool limited; /* restrict writes to the damaged rectangle */
    struct rect limit;
    /* While clipped, drawing only shows inside clip, a rectangle with
     * corners rounded to clip_corners, with antialiased edges. Those must
     * fit, as canvas_fit makes them. */
    bool clipped;
    struct rect clip;
    struct corners clip_corners;
};

/* Scale is in 120ths, as wp_fractional_scale_v1 reports it: 120 is 1x, 180 is
 * 1.5x. Layout is in logical pixels; these convert to buffer pixels. */
int scale_length(int logical, unsigned scale120);
/* Converts both edges, so rects that touch in logical pixels still touch. */
struct rect scale_rect(struct rect r, unsigned scale120);

/* The rectangle between these edges, each at the nearest whole pixel. An app
 * can ask for any size, so what is further out than CANVAS_FAR stops there:
 * past an int's range a float can't be one, nor can x + w. */
enum { CANVAS_FAR = 1 << 29 };
struct rect canvas_rect(float left, float top, float right, float bottom);

/* The part of r that drawing can change. For r, and for limit and clip while
 * they count, x + w and y + h have to fit in an int. */
struct rect canvas_bounds(const struct canvas *canvas, struct rect r);
/* Paint one pixel, covered from 0 to 1. It must be inside canvas_bounds. */
void canvas_blend(struct canvas *canvas, int x, int y, uint32_t argb,
                  float coverage);

/* Colours passed in are straight (not premultiplied) 0xAARRGGBB. */
void canvas_clear(struct canvas *canvas, uint32_t argb);
void canvas_blit(struct canvas *canvas, struct rect r, const uint32_t *pixels);
/* The same, scaled: pixel (0, 0) of r shows what is at (x, y) in pixels, w x h
 * of them, and the next one what is step_x or step_y further on. It picks the
 * nearest, which is quick, for a picture that will soon be there at its size.
 */
struct stretch {
    int w, h;
    float x, y, step_x, step_y;
};
void canvas_stretch(struct canvas *canvas, struct rect r,
                    const uint32_t *pixels, struct stretch from);
void canvas_fill(struct canvas *canvas, struct rect r, uint32_t argb);
/* The same radius for every corner. */
struct corners canvas_corners(float radius);
/* Is any of them round? */
bool canvas_rounded(struct corners c);
/* The corners that r has room for. Two on one side get half of it each, or what
 * the other leaves, so a large radius on all four makes a pill. */
struct corners canvas_fit(struct rect r, struct corners c);
/* Make r fully transparent, but for what is outside its rounded corners. */
void canvas_erase(struct canvas *canvas, struct rect r, struct corners corners);
/* Make what is outside the canvas's rounded corners transparent. */
void canvas_round(struct canvas *canvas, struct corners corners);
/* The part of row y of r that is at least half covered. */
struct rect canvas_row(struct rect r, struct corners corners, int y);
/* A filled rectangle with rounded corners that fit, or are a little less round
 * than those of a box around it. Edges are antialiased. */
void canvas_fill_corners(struct canvas *canvas, struct rect r,
                         struct corners corners, uint32_t argb);
/* The same radius for all, as far as it fits. */
void canvas_fill_rounded(struct canvas *canvas, struct rect r, float radius,
                         uint32_t argb);
/* An outline drawn inside r, thickness pixels wide. */
void canvas_outline(struct canvas *canvas, struct rect r, int thickness,
                    uint32_t argb);

/* A line with round ends, and part of the ring that just fits in r, from and to
 * in turns clockwise from the top. thickness is in pixels. Antialiased. */
void canvas_line(struct canvas *canvas, float x1, float y1, float x2, float y2,
                 float thickness, uint32_t argb);
void canvas_arc(struct canvas *canvas, struct rect r, float thickness,
                float from, float to, uint32_t argb);

/* Decode one UTF-8 character from *text and advance past it. Invalid bytes
 * decode as U+FFFD, one byte at a time. Returns 0 at the end of the string. */
uint32_t utf8_next(const char **text);

/* One line of text that has to fit in room pixels. */
struct text_line {
    const char *start, *end; /* without the spaces it broke at */
    int width;
};
/* Take a line off text. It ends at a \n, or as in a browser after a space or a
 * hyphen inside a word. A word too long for the room sticks out. text becomes
 * NULL after the last line. For text being edited, every character has a place
 * to put the caret: a long word is broken, and a \n at the end starts a line.
 * That is when tab isn't 0: how many columns apart its tab stops are. */
struct text_line canvas_next_line(const struct tiny_font *font,
                                  const char **text, int room, int tab);
/* The column after the character c at this one. */
int canvas_next_column(uint32_t c, int column, int tab);

/* Text at the font's current size. y is the baseline. */
int canvas_text_width(const struct tiny_font *font, const char *text);
void canvas_text(struct canvas *canvas, struct tiny_font *font, int x, int y,
                 const char *text, bool bold, uint32_t argb);

#endif
