/* swc_collapse, made only of what swan.h gives every app. */
#include "misuse.h"
#include "swan.h"

bool swc_collapse_at(const char *site, sw_ui *ui, const char *text, bool *open,
                     const sw_style *styles, int count) {
    if (!text || !open)
        component_misuse("swc_collapse: pass text, and the address of a bool, "
                         "such as &s->open");

    sw_style style = sw__array(styles, count);
    sw_look look = sw_look_of(ui, style);
    int height = look.sm ? 24 : look.lg ? 40 : SW_ROW_HEIGHT;
    sw_style type = look.text_px ? sw_s.text.px((float)look.text_px)
                    : look.sm    ? sw_s.text.xs
                    : look.lg    ? sw_s.text.base
                                 : sw_s.text.sm;
    sw_style weight = look.bold ? sw_s.font.bold : type;
    /* A square for the arrow, then the text. */
    int width = height + sw_text_size(ui, text, type, weight).w + 8;

    sw_pointer p;
    sw_rect r =
        sw_space(ui, width, height, sw_s.w_auto, sw_s.h_auto, sw_s.press(&p),
                 sw_s.id(site), style, sw_s.bg.transparent);
    if (p.clicked)
        *open = !*open;

    uint32_t back = look.has_bg ? look.bg : look.surface;
    uint32_t ink = look.has_text ? look.text
                   : look.has_bg ? look.bg_content
                                 : look.content;
    int radius = look.radius >= 0 ? look.radius : look.theme_radius;
    if (look.has_bg || p.over)
        sw_fill_argb(ui, r, radius, p.over ? sw_mix(back, ink, 0.1f) : back);
    if (look.disabled)
        ink = sw_mix(back, ink, 0.6f);

    float middle = (float)r.h / 2, a = look.sm ? 2.5f : look.lg ? 4 : 3;
    float thick = look.lg ? 2 : 1.5f;
    if (*open) {
        sw_line_argb(ui, middle - 1.5f * a, middle - 0.75f * a, middle,
                     middle + 0.75f * a, thick, ink);
        sw_line_argb(ui, middle, middle + 0.75f * a, middle + 1.5f * a,
                     middle - 0.75f * a, thick, ink);
    } else {
        sw_line_argb(ui, middle - 0.75f * a, middle - 1.5f * a,
                     middle + 0.75f * a, middle, thick, ink);
        sw_line_argb(ui, middle + 0.75f * a, middle, middle - 0.75f * a,
                     middle + 1.5f * a, thick, ink);
    }
    sw_rect rest = { r.h, 0, r.w - r.h, r.h };
    sw_text_in_argb(ui, rest, text, ink, type, weight);
    sw_space_end(ui);
    return *open;
}
