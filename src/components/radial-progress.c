/* swc_radial_progress, made only of what swan.h gives every app. */
#include "swan.h"
#include <math.h>
#include <stdio.h>

void swc_radial_progress_with(sw_ui *ui, float percent, const sw_style *styles,
                              int count) {
    sw_style style = sw__array(styles, count);
    sw_look look = sw_look_of(ui, style);
    int size = look.sm ? 40 : look.lg ? 96 : 64;
    sw_rect r = sw_space(ui, size, size, style, sw_s.bg.transparent);
    int across = r.w < r.h ? r.w : r.h;
    float thick = fmaxf(2, (float)across / 11);
    uint32_t fill = look.has_bg ? look.bg : sw_argb(ui, sw_c.primary);

    percent = isfinite(percent) ? fminf(fmaxf(percent, 0), 100) : 0;
    sw_arc_argb(ui, r, thick, 0, 1, (look.content & 0xffffff) | 0x33000000);
    sw_arc_argb(ui, r, thick, 0, percent / 100, fill);
    /* Smaller, the text wouldn't fit. */
    if (across >= 48) {
        char text[8];
        int px = look.text_px ? look.text_px : across / 5;
        snprintf(text, sizeof text, "%d%%", (int)(percent + 0.5f));
        sw_text_in_argb(ui, r, text, look.has_text ? look.text : look.content,
                        sw_s.text.px((float)(px < 255 ? px : 255)),
                        look.bold ? sw_s.font.bold : sw_s.text.center,
                        sw_s.text.center);
    }
    sw_space_end(ui);
}
