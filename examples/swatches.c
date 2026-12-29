/* Preview theme colours and switch themes at runtime. */
#include "swan.h"

struct state {
    int start;
};

static void draw(sw_ui *ui, void *data) {
    struct state *s = data;
    sw_label(ui, "Theme studio", sw_s.text._2xl, sw_s.font.bold);

    sw_div(ui, sw_s.flex_row) {
        sw_color roles[] = { sw_c.primary, sw_c.secondary, sw_c.accent,
                             sw_c.success, sw_c.warning,   sw_c.error };
        for (int i = 0; i < 6; i++)
            sw_fill(ui, sw_space(ui, 50, 28), 6, roles[i]);
    }
    sw_div(ui, sw_s.grid_cols(3)) {
        for (int id = s->start; id < s->start + 6; id++) {
            const char *name = sw_theme_at(id);
            if (!name)
                break;
            sw_key(ui, id) {
                if (sw_btn(ui, name, sw_s.sm, sw_s.outline))
                    sw_set_theme(ui, name);
            }
        }
    }
    if (sw_btn(ui, "Next page", sw_s.ghost))
        s->start = sw_theme_at(s->start + 6) ? s->start + 6 : 0;
    sw_label(ui, sw_theme_name(ui), sw_s.text.center, sw_s.text.muted);
}

int main(void) {
    struct state state = { 0 };
    sw_app app = {
        .name = "swatches",
        .theme = "catppuccin",
        .width = 360,
        .height = 214,
        .draw = draw,
        .state = &state,
    };
    return sw_run(&app);
}
