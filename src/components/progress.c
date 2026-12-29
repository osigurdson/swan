/* sw_progress, made only of what swan.h gives every app. */
#include "swan.h"
#include <math.h>

void sw_progress_with(sw_ui *ui, float percent, const sw_style *styles,
                      int count) {
    sw_style style = sw__array(styles, count);
    sw_look look = sw_look_of(ui, style);
    sw_rect r = sw_space(ui, 120,
                         look.sm   ? 6
                         : look.lg ? 12
                                   : 8,
                         style, sw_s.bg.transparent);
    int radius = look.radius >= 0 ? look.radius : r.h / 2;
    uint32_t fill = look.has_bg ? look.bg : sw_argb(ui, sw_c.primary);

    percent = isfinite(percent) ? fminf(fmaxf(percent, 0), 100) : 0;
    sw_fill_argb(ui, r, radius, (look.content & 0xffffff) | 0x33000000);
    /* Clip to the track, so a short level keeps the track's ends. */
    sw_clip(ui, r, radius) {
        sw_rect level = r;
        level.w = (int)((float)r.w * percent / 100 + 0.5f);
        sw_fill_argb(ui, level, 0, fill);
    }
    sw_space_end(ui);
}
