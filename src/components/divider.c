/* swc_divider, made only of what swan.h gives every app. */
#include "misuse.h"
#include "swan.h"

void swc_divider_with(sw_ui *ui, const char *text, const sw_style *styles,
                      int count) {
    if (!text)
        component_misuse(
            "swc_divider: text is NULL; pass \"\" for only a line");

    sw_style style = sw__array(styles, count);
    sw_look look = sw_look_of(ui, style);
    sw_style type = look.text_px ? sw_s.text.px((float)look.text_px)
                    : look.lg    ? sw_s.text.sm
                                 : sw_s.text.xs;
    sw_rect size = { 0 };
    if (text[0])
        size = sw_text_size(ui, text, type);
    sw_rect r = sw_space(ui, text[0] ? size.w + 48 : 16, text[0] ? size.h : 1,
                         sw_s.w_full, style, sw_s.bg.transparent);
    uint32_t line =
        look.has_bg ? look.bg : sw_mix(look.surface, look.content, 0.2f);
    uint32_t ink =
        look.has_text ? look.text : sw_mix(look.surface, look.content, 0.65f);
    int gap = text[0] ? size.w + 16 : 0, side = (r.w - gap) / 2;

    if (text[0]) {
        sw_fill_argb(ui, (sw_rect){ 0, r.h / 2, side, 1 }, 0, line);
        sw_fill_argb(ui, (sw_rect){ r.w - side, r.h / 2, side, 1 }, 0, line);
        sw_text_in_argb(ui, r, text, ink, type, sw_s.text.center);
    } else {
        sw_fill_argb(ui, (sw_rect){ 0, r.h / 2, r.w, 1 }, 0, line);
    }
    sw_space_end(ui);
}
