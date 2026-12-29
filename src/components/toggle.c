/* swc_toggle, made only of what swan.h gives every app. */
#include "choice.h"
#include "misuse.h"
#include "swan.h"

bool swc_toggle_at(const char *site, sw_ui *ui, const char *text, bool *on,
                   const sw_style *styles, int count) {
    if (!text || !on)
        component_misuse("swc_toggle: pass text, such as \"\", and the address "
                         "of a bool, such as &s->on");

    struct choice c =
        choice_begin(site, ui, text, 1.75f, sw__array(styles, count));
    int radius = c.radius >= 0 ? c.radius : c.mark.h / 2;
    int inset = c.mark.h < 16 ? 2 : 3, size = c.mark.h - 2 * inset;
    if (c.clicked)
        *on = !*on;
    sw_rect thumb = { *on ? c.mark.w - inset - size : inset, c.mark.y + inset,
                      size, size };
    if (*on)
        sw_fill_argb(ui, c.mark, radius, c.fill);
    else
        sw_border_argb(ui, c.mark, radius, c.line, c.surface);
    sw_fill_argb(ui, thumb, radius > inset ? radius - inset : 0,
                 *on ? c.on : c.line);
    sw_space_end(ui);
    return c.clicked;
}
