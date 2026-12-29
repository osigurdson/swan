/* sw_radio, made only of what swan.h gives every app. */
#include "choice.h"
#include "misuse.h"
#include "swan.h"

bool sw_radio_at(const char *site, sw_ui *ui, const char *text, int *value,
                 int choice, const sw_style *styles, int count) {
    if (!text || !value)
        component_misuse("sw_radio: pass text, such as \"\", and the address "
                         "of an int, such as &s->size");

    struct choice c = choice_begin(site, ui, text, 1, sw__array(styles, count));
    bool changed = c.clicked && *value != choice;
    int radius = c.radius >= 0 ? c.radius : c.mark.h / 2;
    if (changed)
        *value = choice;
    if (*value == choice) {
        int inset = (c.mark.h * 3 + 5) / 10;
        sw_rect dot = { inset, c.mark.y + inset, c.mark.w - 2 * inset,
                        c.mark.h - 2 * inset };
        sw_fill_argb(ui, c.mark, radius, c.fill);
        sw_fill_argb(ui, dot, radius, c.on);
    } else {
        sw_border_argb(ui, c.mark, radius, c.line, c.surface);
    }
    sw_space_end(ui);
    return changed;
}
