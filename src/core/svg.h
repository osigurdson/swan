/* Internal: SVG files, for picture.c: shapes, lines and gradients. As there,
 * nothing in a file is trusted, and what drawing it may take has a limit. */
#ifndef SWAN_SVG_H
#define SWAN_SVG_H

#include "picture.h"

enum {
    SVG_HEAD = 64 << 10,       /* its size is in this many bytes */
    SVG_MOST_BYTES = 16 << 20, /* the file */
};

/* Could a file that starts like this be one? */
bool sw__svg_is(const unsigned char *bytes, size_t size);
/* As the ones for pictures. size may be of the first SVG_HEAD bytes only. */
const char *sw__svg_size(const unsigned char *bytes, size_t size, float *width,
                         float *height);
const char *sw__svg_draw(const unsigned char *bytes, size_t size,
                         struct picture_part part, uint32_t *pixels, int w,
                         int h, unsigned *lacks);
/* What bit i of lacks is, or NULL after the last. */
const char *sw__svg_lack(int i);

#endif
