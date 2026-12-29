/* A panel with left, centre and right sections, the centre truly centred. */
#include "swan.h"

static void draw(sw_ui *ui, void *state) {
    (void)state;

    sw_div(ui, sw_s.flex_row, sw_s.items.center, sw_s.p(1), sw_s.bg.base_200,
           sw_s.rounded.lg) {
        /* The two flex_1 sides are the same width... */
        sw_div(ui, sw_s.flex_row, sw_s.flex_1, sw_s.gap(1), sw_s.items.center) {
            sw_btn(ui, "1", sw_s.sm, sw_s.primary);
            sw_btn(ui, "2", sw_s.sm, sw_s.ghost);
            sw_btn(ui, "3", sw_s.sm, sw_s.ghost);
        }
        /* ...so this sits in the middle of the bar. */
        sw_label(ui, "14:05", sw_s.font.bold);
        sw_div(ui, sw_s.flex_row, sw_s.flex_1, sw_s.justify.end,
               sw_s.items.center) {
            sw_label(ui, "vol 40%", sw_s.text.muted);
            sw_label(ui, "bat 76%");
        }
    }
}

int main(void) {
    sw_app app = {
        .name = "layout",
        .width = 440,
        .height = 52,
        .draw = draw,
    };

    return sw_run(&app);
}
