/* sw_range, made only of what swan.h gives every app. */
#include "misuse.h"
#include "swan.h"
#include <math.h>

/* While it is dragged: how far from the thumb's centre it was caught. */
struct range_grab {
    bool held;
    float offset;
};

static int range_percent(float value) {
    return (int)(fminf(fmaxf(value, 0), 100) + 0.5f);
}

/* The thumb is a circle as tall as the range, so its centre stops half of
 * that short of each end. */
bool sw_range_at(const char *site, sw_ui *ui, int *value,
                 const sw_style *styles, int count) {
    if (!value)
        component_misuse("sw_range: value is NULL; pass the address of an int, "
                         "such as &volume");

    sw_style style = sw__array(styles, count);
    sw_look look = sw_look_of(ui, style);
    sw_pointer p;
    sw_rect r =
        sw_space(ui, 120,
                 look.sm   ? 16
                 : look.lg ? 24
                           : 20,
                 sw_s.press(&p), sw_s.id(site), style, sw_s.bg.transparent);
    struct range_grab *grab = sw_remember(ui, struct range_grab);
    int size = r.h < r.w ? r.h : r.w, travel = r.w - size;
    int old = *value, shown = range_percent((float)old);

    if (p.down && travel > 0) {
        float at = p.x - (float)size / 2;
        if (!grab->held) {
            /* Caught by the thumb, it mustn't jump. */
            float off = at - (float)(travel * shown) / 100;
            grab->offset = fabsf(off) <= (float)size / 2 ? off : 0;
        }
        shown = range_percent((at - grab->offset) * 100 / (float)travel);
        *value = shown;
    }
    grab->held = p.down;

    uint32_t fill = look.disabled
                        ? sw_mix(look.surface, look.content, 100 / 256.0f)
                    : look.has_bg ? look.bg
                                  : sw_argb(ui, sw_c.primary);
    int thumb = (travel * shown + 50) / 100;
    int thick = (r.h * 2 + 2) / 5, inset = (size * 3 + 5) / 10;
    sw_rect track = { 0, (r.h - thick) / 2, r.w, thick };
    sw_fill_argb(ui, track, thick / 2, (look.content & 0xffffff) | 0x33000000);
    track.w = thumb + size / 2;
    sw_fill_argb(ui, track, thick / 2, fill);
    sw_fill_argb(ui, (sw_rect){ thumb, 0, size, r.h }, size / 2, fill);
    sw_fill_argb(
        ui,
        (sw_rect){ thumb + inset, inset, size - 2 * inset, r.h - 2 * inset },
        size / 2 - inset, look.surface);
    sw_space_end(ui);
    return *value != old;
}
