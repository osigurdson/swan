/* swc_alert, made only of what swan.h gives every app. */
#include "misuse.h"
#include "swan.h"

void swc_alert_with(sw_ui *ui, const char *text, const sw_style *styles,
                    int count) {
    if (!text)
        component_misuse(
            "swc_alert: text is NULL; pass a string, such as \"\"");

    sw_style style = sw__array(styles, count);
    sw_look look = sw_look_of(ui, style);
    int pad = look.sm ? 10 : look.lg ? 16 : 12;
    sw_style type = look.text_px ? sw_s.text.px((float)look.text_px)
                    : look.sm    ? sw_s.text.xs
                    : look.lg    ? sw_s.text.base
                                 : sw_s.text.sm;
    sw_style weight = look.bold ? sw_s.font.bold : type;
    sw_style where = look.centre  ? sw_s.text.center
                     : look.right ? sw_s.text.right
                                  : sw_s.text.left;
    /* As tall as a button of its size, until the text wraps. */
    int height = look.sm ? 28 : look.lg ? 48 : 40;
    float above = (float)(height - sw_text_size(ui, "", type).h) / 2;
    int radius = look.radius >= 0 ? look.radius : look.theme_radius;

    sw_div(ui, sw_s.id("swc_alert"), sw_s.bg.base_300, sw_s.px_px((float)pad),
           sw_s.py_px(above), sw_s.rounded.px((float)radius), style)
        sw_label(ui, text, type, weight, where);
}
