#ifndef SWAN_TITLEBAR_H
#define SWAN_TITLEBAR_H

/* Swan's own title bar, for a desktop that draws none, which is mostly GNOME.
 * It is like those of GNOME's apps: only Close. The desktop shows the name
 * where it lists windows. A double click maximizes, and a right click has the
 * desktop's menu, with the rest. */
enum title_part { TITLE_NONE, TITLE_DRAG, TITLE_CLOSE };
enum { TITLE_HEIGHT = 32, TITLE_ROUND = 12 };

/* y is relative to the content origin, just below the title. */
static inline enum title_part title_hit(int width, int x, int y) {
    if (y >= 0 || y < -TITLE_HEIGHT || x < 0 || x >= width)
        return TITLE_NONE;
    /* Leave as much to drag. */
    return width >= 2 * TITLE_HEIGHT && width - x <= TITLE_HEIGHT ? TITLE_CLOSE
                                                                  : TITLE_DRAG;
}
#endif
