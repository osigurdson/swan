/* swc_stat, made only of what swan.h gives every app. */
#include "misuse.h"
#include "swan.h"

void swc_stat_with(sw_ui *ui, const char *title, const char *value,
                   const char *more, const sw_style *styles, int count) {
    if (!title || !value || !more)
        component_misuse("swc_stat: pass a title, a value and more about it; "
                         "\"\" leaves out the last");

    sw_style style = sw__array(styles, count);
    sw_look look = sw_look_of(ui, style);
    sw_style small = look.lg ? sw_s.text.sm : sw_s.text.xs;

    sw_div(ui, sw_s.gap(0), style) {
        sw_label(ui, title, small, sw_s.text.muted);
        sw_label(ui, value, sw_s.font.bold, sw_s.text.fit,
                 look.text_px ? sw_s.text.px((float)look.text_px)
                 : look.sm    ? sw_s.text.lg
                 : look.lg    ? sw_s.text.px(32)
                              : sw_s.text._2xl);
        if (more[0])
            sw_label(ui, more, small, sw_s.text.muted);
    }
}
