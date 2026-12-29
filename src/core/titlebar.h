#ifndef SWAN_TITLEBAR_H
#define SWAN_TITLEBAR_H

enum title_part { TITLE_NONE, TITLE_DRAG, TITLE_CLOSE, TITLE_MAX, TITLE_MIN };
enum { TITLE_HEIGHT = 32 };

static inline int title_button_width(int width) {
    return width < 4 * TITLE_HEIGHT ? width / 4 : TITLE_HEIGHT;
}

/* y is relative to the content origin, just below the title. */
static inline enum title_part title_hit(int width, int x, int y) {
    if (y >= 0 || y < -TITLE_HEIGHT || x < 0 || x >= width)
        return TITLE_NONE;
    int w = title_button_width(width);
    if (w < 12)
        return TITLE_DRAG;
    int right = width - x;
    return right <= w       ? TITLE_CLOSE
           : right <= 2 * w ? TITLE_MAX
           : right <= 3 * w ? TITLE_MIN
                            : TITLE_DRAG;
}
#endif
