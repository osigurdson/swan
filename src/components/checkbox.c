/* sw_checkbox, made only of what swan.h gives every app. */
#include "choice.h"
#include "misuse.h"
#include "swan.h"

bool sw_checkbox_at(const char *site, sw_ui *ui, const char *text, bool *on,
                    const sw_style *styles, int count) {
    if (!text || !on)
        component_misuse("sw_checkbox: pass text, such as \"\", and the "
                         "address of a bool, such as &s->on");

    struct choice c = choice_begin(site, ui, text, 1, sw__array(styles, count));
    int radius = c.radius >= 0 ? c.radius : 4;
    if (c.clicked)
        *on = !*on;
    if (*on) {
        float size = (float)c.mark.h, top = (float)c.mark.y;
        sw_fill_argb(ui, c.mark, radius, c.fill);
        sw_line_argb(ui, 0.26f * size, top + 0.53f * size, 0.43f * size,
                     top + 0.70f * size, 0.12f * size, c.on);
        sw_line_argb(ui, 0.43f * size, top + 0.70f * size, 0.75f * size,
                     top + 0.32f * size, 0.12f * size, c.on);
    } else {
        sw_border_argb(ui, c.mark, radius, c.line, c.surface);
    }
    sw_space_end(ui);
    return c.clicked;
}
