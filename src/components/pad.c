/* swc_pad, made only of what swan.h gives every app. */
#include "misuse.h"
#include "swan.h"
#include <math.h>

static float pad_unit(float value) {
    return fminf(fmaxf(value, 0), 1);
}

bool swc_pad_at(const char *site, sw_ui *ui, float *x, float *y,
                const sw_style *styles, int count) {
    if (!x || !y)
        component_misuse(
            "swc_pad: pass the addresses of two floats, such as &s->x, &s->y");

    sw_style style = sw__array(styles, count);
    sw_look look = sw_look_of(ui, style);
    int size = look.sm ? 12 : look.lg ? 20 : 16;
    sw_pointer p;
    sw_rect r = sw_space(ui, 160, 96, sw_s.press(&p), sw_s.id(site), style,
                         sw_s.bg.transparent);
    /* How far the dot can go and stay inside. */
    float across = (float)(r.w - size), down = (float)(r.h - size);
    float half = (float)size / 2, old_x = *x, old_y = *y;

    if (p.down && across > 0 && down > 0) {
        *x = pad_unit((p.x - half) / across);
        *y = 1 - pad_unit((p.y - half) / down);
    }
    sw_rect dot = { (int)(pad_unit(*x) * across + 0.5f),
                    (int)((1 - pad_unit(*y)) * down + 0.5f), size, size };
    uint32_t fill = look.has_bg ? look.bg : sw_argb(ui, sw_c.primary);
    if (look.disabled)
        fill = sw_mix(look.surface, look.content, 0.4f);
    else if (p.down)
        fill = sw_mix(fill, look.content, 0.25f);
    sw_fill_argb(ui, r, look.radius >= 0 ? look.radius : 8,
                 sw_mix(look.surface, look.content, 0.12f));
    sw_fill_argb(ui, dot, size / 2, fill);
    sw_space_end(ui);
    return *x != old_x || *y != old_y;
}
