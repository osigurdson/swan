#ifndef SWAN_CHOICE_H
#define SWAN_CHOICE_H

#include "swan.h"

/* What a checkbox, a radio and a toggle share: a mark with text after it, and
 * a click on either. */
struct choice {
    sw_rect mark;
    bool clicked;
    int radius;             /* from sw_s.rounded, or -1 */
    uint32_t fill, on;      /* when picked: the mark, and what is on it */
    uint32_t line, surface; /* when not */
};

/* The mark is as tall as asked for by the size, and wide times as wide. */
static inline struct choice choice_begin(const char *site, sw_ui *ui,
                                         const char *text, float wide,
                                         sw_style style) {
    sw_look look = sw_look_of(ui, style);
    int size = look.sm ? 14 : look.lg ? 22 : 18;
    int height = look.sm ? 20 : look.lg ? 32 : 24;
    int across = (int)((float)size * wide), gap = look.sm ? 6 : 8;
    sw_style type = look.text_px ? sw_s.text.px((float)look.text_px)
                    : look.sm    ? sw_s.text.xs
                    : look.lg    ? sw_s.text.base
                                 : sw_s.text.sm;
    sw_style weight = look.bold ? sw_s.font.bold : type;
    int width = text[0] ? sw_text_size(ui, text, type, weight).w + gap : 0;

    sw_pointer p;
    sw_rect r =
        sw_space(ui, across + width, height, sw_s.w_auto, sw_s.h_auto,
                 sw_s.press(&p), sw_s.id(site), style, sw_s.bg.transparent);
    uint32_t ink = look.has_text ? look.text : look.content;
    struct choice c = {
        .mark = { 0, (r.h - size) / 2, across, size },
        .clicked = p.clicked,
        .radius = look.radius,
        .fill = look.has_bg ? look.bg : sw_argb(ui, sw_c.primary),
        .on = look.has_bg ? look.bg_content : sw_argb(ui, sw_c.primary_content),
        .line = sw_mix(look.surface, look.content, p.over ? 0.75f : 0.5f),
        .surface = look.surface,
    };
    if (look.disabled) {
        c.fill = c.line = sw_mix(look.surface, look.content, 0.3f);
        c.on = look.surface;
        ink = sw_mix(look.surface, look.content, 0.6f);
    }
    sw_rect rest = { across + gap, 0, r.w - across - gap, r.h };
    if (text[0])
        sw_text_in_argb(ui, rest, text, ink, type, weight);
    return c;
}

#endif
