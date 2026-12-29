#ifndef SWAN_PATH_H
#define SWAN_PATH_H

#include "canvas.h"

/* Draw lines along an SVG path, whose 0, 0 is at x, y and whose units are scale
 * pixels. False, and nothing is drawn, if the path can't be read. */
bool path_draw(struct canvas *canvas, const char *path, float x, float y,
               float scale, float thickness, uint32_t argb);

#endif
