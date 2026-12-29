/* sw_btn, made only of what swan.h gives every app. */
#include "misuse.h"
#include "swan.h"

bool sw_btn_at(const char *site, sw_ui *ui, const char *text,
               const sw_style *styles, int count) {
    if (!text)
        component_misuse("sw_btn: text is NULL; pass a string, such as \"\"");

    sw_style style = sw__array(styles, count);
    sw_look look = sw_look_of(ui, style);
    int height = look.sm ? 24 : look.lg ? 40 : SW_ROW_HEIGHT;
    int pad = look.sm ? 8 : look.lg ? 16 : 12;
    int narrowest = look.sm ? 40 : look.lg ? 80 : 64;
    sw_style type = look.text_px ? sw_s.text.px((float)look.text_px)
                    : look.sm    ? sw_s.text.xs
                    : look.lg    ? sw_s.text.base
                                 : sw_s.text.sm;
    sw_style where = look.left    ? sw_s.text.left
                     : look.right ? sw_s.text.right
                                  : sw_s.text.center;
    /* Bold is already in look, so the text needn't read style again. */
    int words = (look.bold ? sw_text_size(ui, text, type, sw_s.font.bold)
                           : sw_text_size(ui, text, type))
                    .w;
    int icon = !look.icon ? 0 : look.sm ? 14 : look.lg ? 20 : 16;
    int gap = icon && text[0] ? (look.sm ? 5 : 8) : 0;
    int width = icon + gap + words + 2 * pad;
    if (icon && !text[0])
        width = narrowest = height;

    sw_pointer p;
    sw_rect r = sw_space(ui, width < narrowest ? narrowest : width, height,
                         sw_s.w_auto, sw_s.h_auto, sw_s.press(&p),
                         sw_s.id(site), style, sw_s.bg.transparent);

    /* Pressed somewhere else, the mouse isn't over this one. */
    bool hover = p.over, down = p.over && p.down && !p.clicked;
    uint32_t surface = look.surface, content = look.content;
    uint32_t face, line = 0, ink;
    if (look.outline) {
        /* A line in the colour; filled with it on hover. */
        uint32_t color = look.has_bg ? look.bg : content;
        uint32_t on = look.has_bg ? look.bg_content : surface;
        line = color;
        face = down ? sw_mix(color, on, 48 / 256.0f) : hover ? color : surface;
        ink = hover ? on : look.has_text ? look.text : color;
    } else if (look.ghost) {
        /* Just text, with a faint face on hover. */
        ink = look.has_text ? look.text : look.has_bg ? look.bg : content;
        face =
            !hover ? 0 : (ink & 0xffffff) | (down ? 0x3d000000u : 0x1f000000u);
    } else {
        uint32_t bg = look.has_bg ? look.bg : sw_argb(ui, sw_c.neutral);
        uint32_t on =
            look.has_bg ? look.bg_content : sw_argb(ui, sw_c.neutral_content);
        face = down    ? sw_mix(bg, on, 60 / 256.0f)
               : hover ? sw_mix(bg, on, 30 / 256.0f)
                       : bg;
        ink = look.has_text ? look.text : on;
        line = look.has_bg ? 0 : sw_mix(bg, on, 0.25f);
    }
    if (look.disabled) {
        /* Use the surrounding surface's contrast even for accent buttons. */
        if (!look.outline && !look.ghost)
            face = sw_mix(surface, content, 28 / 256.0f);
        if (line)
            line = sw_mix(surface, content, 0.25f);
        ink = sw_mix(surface, content, 156 / 256.0f);
    }

    int radius = look.radius >= 0 ? look.radius : look.theme_radius;
    if (line)
        sw_border_argb(ui, r, radius, line, face);
    else if (face)
        sw_fill_argb(ui, r, radius, face);
    sw_rect inside = { pad, 0, r.w - 2 * pad, r.h };
    if (icon) {
        int spare = r.w - icon - gap - words;
        int at = !text[0]     ? spare / 2
                 : look.left  ? pad
                 : look.right ? spare - pad
                              : spare / 2;
        if (text[0] && at < pad)
            at = pad;
        sw_rect box = { at, (r.h - icon) / 2, icon, icon };
        sw_path_argb(ui, box, look.icon, 24, (float)icon / 12, ink);
        inside.x = at + icon + gap;
        inside.w = r.w - inside.x - pad;
        where = sw_s.text.left;
    }
    if (look.bold)
        sw_text_in_argb(ui, inside, text, ink, type, where, sw_s.font.bold);
    else
        sw_text_in_argb(ui, inside, text, ink, type, where);
    sw_space_end(ui);
    return p.clicked;
}

bool sw_btn_with(sw_ui *ui, const char *text, const sw_style *styles,
                 int count) {
    return sw_btn_at("", ui, text, styles, count);
}
