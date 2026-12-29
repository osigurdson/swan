/* swc_badge, made only of what swan.h gives every app. */
#include "misuse.h"
#include "swan.h"

void swc_badge_with(sw_ui *ui, const char *text, const sw_style *styles,
                    int count) {
    if (!text)
        component_misuse(
            "swc_badge: text is NULL; pass a string, such as \"\"");

    sw_style style = sw__array(styles, count);
    sw_look look = sw_look_of(ui, style);
    int height = look.sm ? 16 : look.lg ? 26 : 20;
    int pad = look.sm ? 6 : look.lg ? 10 : 8;
    sw_style type = look.text_px ? sw_s.text.px((float)look.text_px)
                    : look.sm    ? sw_s.text.px(10)
                    : look.lg    ? sw_s.text.sm
                                 : sw_s.text.xs;
    sw_style weight = look.bold ? sw_s.font.bold : type;
    int width = sw_text_size(ui, text, type, weight).w + 2 * pad;
    uint32_t bg = look.has_bg ? look.bg : sw_argb(ui, sw_c.neutral);
    uint32_t ink =
        look.has_bg ? look.bg_content : sw_argb(ui, sw_c.neutral_content);

    /* It keeps its size in a stack or a row, as an icon does. */
    sw_rect r = sw_space(ui, width < height ? height : width, height, style,
                         sw_s.bg.transparent);
    int radius = look.radius >= 0 ? look.radius : r.h / 2;
    if (look.outline || look.ghost) {
        ink = look.has_bg ? bg : look.content;
        if (look.outline)
            sw_border_argb(ui, r, radius, ink, look.surface);
    } else {
        sw_fill_argb(ui, r, radius, bg);
    }
    sw_text_in_argb(ui, r, text, look.has_text ? look.text : ink, type, weight,
                    sw_s.text.center);
    sw_space_end(ui);
}
