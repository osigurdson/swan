/* sw_icon, made only of what swan.h gives every app. */
#include "misuse.h"
#include "swan.h"

void sw_icon_with(sw_ui *ui, const char *icon, const sw_style *styles,
                  int count) {
    if (!icon)
        component_misuse("sw_icon: icon is NULL; pass one from swan-icons.h, "
                         "such as sw_icon_wifi");

    sw_style style = sw__array(styles, count);
    sw_look look = sw_look_of(ui, style);
    int size = look.sm ? 16 : look.lg ? 24 : 20;
    /* sw_s.bg and sw_s.rounded make a tile of it. */
    sw_rect r = sw_space(ui, size, size, style);
    int across = r.w < r.h ? r.w : r.h;
    uint32_t ink = look.has_text ? look.text
                   : look.has_bg ? look.bg_content
                                 : look.content;
    if (across > 0)
        sw_path_argb(ui, r, icon, 24, (float)across / 12, ink);
    sw_space_end(ui);
}
