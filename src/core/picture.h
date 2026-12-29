/* Internal: PNG, JPEG and SVG files, for sw_img. No Wayland, cache or threads
 * here, so tests can feed it broken files. Only one picture may be decoded at a
 * time.
 *
 * Nothing in a file is trusted. Its size is checked before anything is
 * allocated for it, and what decoding may use has a limit. */
#ifndef SWAN_PICTURE_H
#define SWAN_PICTURE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum {
    PICTURE_MOST_PIXELS = 64000000,  /* width times height */
    PICTURE_MOST_SIDE = 65535,       /* as in a JPEG */
    PICTURE_MOST_BYTES = 128 << 20,  /* the file */
    PICTURE_MOST_MEMORY = 512 << 20, /* while decoding, besides the file */
};

/* A picture in memory, or if data is NULL, an open file of size bytes. */
struct picture_source {
    const unsigned char *data;
    size_t size;
    int fd;
};

struct picture_info {
    float width, height; /* the right way up; only an SVG's can be 1.5 */
    int turn;            /* how it is stored: EXIF's orientation, 1 to 8 */
    bool jpeg, svg;
};

/* Part of a picture, in its own pixels, the right way up. */
struct picture_part {
    float x, y, w, h;
};

/* Read the size, from the first few bytes of the file. These return NULL, or
 * what is wrong with it. */
const char *sw__picture_info(const struct picture_source *source,
                             struct picture_info *info);
/* Draw part of a picture, scaled to w x h straight 0xAARRGGBB pixels. The
 * source must be in memory, and info what sw__picture_info says of it. An SVG
 * is drawn at that size, and lacks has a bit for each thing in it that isn't
 * drawn; see sw__svg_lack. */
const char *sw__picture_draw(const struct picture_source *source,
                             const struct picture_info *info,
                             struct picture_part part, uint32_t *pixels, int w,
                             int h, unsigned *lacks);

#endif
