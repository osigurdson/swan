/* Reveal and grade a flashcard, then restart the quiz. */
#include "swan.h"
#include <stdio.h>

struct state {
    int index, known;
    bool reveal;
};

static void draw(sw_ui *ui, void *data) {
    struct state *s = data;
    sw_label(ui, "Capital cities", sw_s.text._2xl, sw_s.font.bold);

    const char *country[] = { "Peru", "Finland", "Kenya", "Japan" };
    const char *city[] = { "Lima", "Helsinki", "Nairobi", "Tokyo" };
    sw_progress(ui, 25.0f * s->index, sw_s.w_full);
    if (s->index == 4) {
        char text[32];
        snprintf(text, sizeof text, "%d of 4 recalled", s->known);
        sw_label(ui, text, sw_s.text.lg);
        if (sw_btn(ui, "Try again"))
            *s = (struct state){ 0 };
        return;
    }
    sw_key(ui, s->index) {
        sw_div(ui, sw_s.items.center, sw_s.justify.center, sw_s.h(23),
               sw_s.bg.base_200, sw_s.rounded.xl) {
            sw_label(ui, country[s->index], sw_s.text._2xl);
            if (s->reveal)
                sw_label(ui, city[s->index], sw_s.text.accent, sw_s.text.lg);
        }
        if (!s->reveal) {
            if (sw_btn(ui, "Show answer"))
                s->reveal = true;
        } else {
            sw_div(ui, sw_s.flex_row) {
                bool missed = sw_btn(ui, "Missed", sw_s.flex_1, sw_s.outline);
                bool known = sw_btn(ui, "Got it", sw_s.flex_1);
                if (missed || known) {
                    s->known += known;
                    s->index++;
                    s->reveal = false;
                }
            }
        }
    }
}

int main(void) {
    struct state state = { 0 };
    sw_app app = {
        .name = "cards",
        .theme = "rose-pine",
        .width = 360,
        .height = 208,
        .draw = draw,
        .state = &state,
    };
    return sw_run(&app);
}
