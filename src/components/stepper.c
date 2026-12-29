/* swc_stepper, made only of what swan.h gives every app. */
#include "misuse.h"
#include "swan.h"
#include <stdio.h>

bool swc_stepper_at(const char *site, sw_ui *ui, int *value, int min, int max,
                    int step, const sw_style *styles, int count) {
    if (!value || min > max || step <= 0)
        component_misuse("swc_stepper: pass the address of an int, a min that "
                         "is no more than max, and a step above 0");

    sw_style style = sw__array(styles, count);
    sw_look look = sw_look_of(ui, style);
    int height = look.sm ? 24 : look.lg ? 40 : SW_ROW_HEIGHT;
    sw_style type = look.text_px ? sw_s.text.px((float)look.text_px)
                    : look.sm    ? sw_s.text.xs
                    : look.lg    ? sw_s.text.base
                                 : sw_s.text.sm;
    sw_style looks = look.outline ? sw_s.outline
                     : look.ghost ? sw_s.ghost
                                  : type;
    /* As wide as its widest number, so it stays put as it changes. */
    char text[16], low[16], high[16];
    snprintf(low, sizeof low, "%d", min);
    snprintf(high, sizeof high, "%d", max);
    int a = sw_text_size(ui, low, type).w, b = sw_text_size(ui, high, type).w;
    uint32_t ink = look.has_text ? look.text : look.content;
    int old = *value;

    sw_div(ui, sw_s.id(site), sw_s.flex_row, sw_s.items.center, sw_s.gap_px(4),
           style, sw_s.bg.transparent) {
        sw_style button = SW_STYLE(sw_s.w_px((float)height),
                                   sw_s.h_px((float)height), type, looks);
        /* long long, as value may be close to the end of an int. */
        if (sw_btn(ui, "-", button,
                   sw_s.disabled(look.disabled || *value <= min))) {
            long long next = (long long)*value - step;
            *value = next < min ? min : next > max ? max : (int)next;
        }
        sw_rect r = sw_space(ui, (a > b ? a : b) + 12, height, sw_s.w_auto,
                             sw_s.grow(1));
        snprintf(text, sizeof text, "%d", *value);
        sw_text_in_argb(ui, r, text,
                        look.disabled ? sw_mix(look.surface, ink, 0.6f) : ink,
                        type, sw_s.text.center);
        if (sw_btn(ui, "+", button,
                   sw_s.disabled(look.disabled || *value >= max))) {
            long long next = (long long)*value + step;
            *value = next < min ? min : next > max ? max : (int)next;
        }
    }
    return *value != old;
}
