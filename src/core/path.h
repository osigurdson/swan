/* Internal: paths in SVG's notation. */
#ifndef SWAN_PATH_H
#define SWAN_PATH_H

#include "canvas.h"

struct path_point {
    float x, y;
};
struct path_segment {
    struct path_point a, b;
    bool starts; /* after a move, not where the last one ended */
    bool closes; /* it goes back to where that was */
};

/* What a path is made of, curves as short lines. Free the segments after. */
struct path_pen {
    struct path_segment *segments;
    int count, capacity;
    int most; /* no more segments than about this, or 0 */
    bool drawing;
    struct path_point at;
    float scale, x, y; /* from the path's grid to pixels */
};

void path_move(struct path_pen *pen, struct path_point to);
void path_line(struct path_pen *pen, struct path_point to);
void path_close(struct path_pen *pen, struct path_point start);
void path_arc(struct path_pen *pen, float rx, float ry, float degrees,
              bool large, bool sweep, struct path_point to);
/* Add a path's segments. False if it can't be read, with those up to there. */
bool path_follow(struct path_pen *pen, const char *path);

/* Read a number, after spaces and commas, and go past it. */
bool path_number(const char **text, float *value);

/* Draw lines along an SVG path, whose 0, 0 is at x, y and whose units are scale
 * pixels. False, and nothing is drawn, if the path can't be read. */
bool path_draw(struct canvas *canvas, const char *path, float x, float y,
               float scale, float thickness, uint32_t argb);

#endif
