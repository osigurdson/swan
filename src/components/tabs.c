/* swc_tabs, made only of what swan.h gives every app. */
#include "misuse.h"
#include "swan.h"

bool swc_tabs_at(const char *site, sw_ui *ui, const char *const *names,
                 int count, int *current, const sw_style *styles,
                 int style_count) {
    if (!names || count < 0 || !current)
        component_misuse("swc_tabs: pass an array of names, its length, and "
                         "the address of an int, such as &s->tab");

    sw_style style = sw__array(styles, style_count);
    sw_look look = sw_look_of(ui, style);
    int height = look.sm ? 20 : look.lg ? 32 : 26;
    int pad = look.sm ? 8 : look.lg ? 16 : 12;
    int radius = look.radius >= 0 ? look.radius : look.theme_radius;
    int inner = radius > 3 ? radius - 3 : radius;
    sw_style type = look.text_px ? sw_s.text.px((float)look.text_px)
                    : look.sm    ? sw_s.text.xs
                    : look.lg    ? sw_s.text.base
                                 : sw_s.text.sm;
    uint32_t face = look.has_bg ? look.bg : sw_argb(ui, sw_c.base_100);
    uint32_t on =
        look.has_bg ? look.bg_content : sw_argb(ui, sw_c.base_content);
    int old = *current;

    sw_div(ui, sw_s.id(site), sw_s.flex_row, sw_s.gap_px(2), sw_s.p_px(3),
           sw_s.rounded.px((float)radius), style, sw_s.bg.base_300) {
        uint32_t back = sw_argb(ui, sw_c.base_300);
        uint32_t content = sw_argb(ui, sw_c.base_content);
        for (int i = 0; i < count; i++) {
            sw_pointer p;
            sw_rect r =
                sw_space(ui, sw_text_size(ui, names[i], type).w + 2 * pad,
                         height, sw_s.w_auto, sw_s.grow(1), sw_s.press(&p),
                         sw_s.disabled(look.disabled));
            if (p.clicked)
                *current = i;
            bool picked = *current == i;
            uint32_t ink =
                picked ? on : sw_mix(back, content, p.over ? 1 : 0.65f);
            if (picked)
                sw_fill_argb(ui, r, inner, face);
            if (look.disabled)
                ink = sw_mix(picked ? face : back, ink, 0.6f);
            sw_text_in_argb(ui, r, names[i], ink, type, sw_s.text.center);
        }
    }
    return *current != old;
}
