#ifndef SWAN_DOTS_H
#define SWAN_DOTS_H

#include "swan.h"

/* Physical pixels. Centre the grid and clip a single dot in tiny canvases. */
enum { DOT_SIZE = 2, DOT_PITCH = 3 };

static inline int dot_count(int span) {
    return 1 + (span - DOT_SIZE) / DOT_PITCH;
}

static inline int dot_offset(int span, int count) {
    return (span - ((count - 1) * DOT_PITCH + DOT_SIZE)) / 2;
}

/* Is a style of this kind in the list, or in a bundle inside it? */
static inline bool has_style(const sw_style *styles, int count,
                             enum sw__style_kind kind) {
    for (int i = 0; i < count; i++) {
        if (styles[i].kind == kind ||
            (styles[i].kind == SW__BUNDLE &&
             has_style(styles[i].list + 1, styles[i].count, kind)))
            return true;
    }
    return false;
}
#endif
