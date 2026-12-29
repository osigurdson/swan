/* A fitted window with two buttons and a disabled state. */
#include "swan.h"
#include <stdio.h>

struct state {
    int count;
};

static void draw(sw_ui *ui, void *data) {
    struct state *state = data;
    char text[32];
    snprintf(text, sizeof text, "Value: %d", state->count);
    sw_label(ui, text);
    sw_div(ui, sw_s.flex_row, sw_s.items.center) {
        if (sw_btn(ui, "Up")) {
            state->count++;
        }

        if (sw_btn(ui, "Down", sw_s.disabled(state->count == 0))) {
            state->count--;
        }
    }
}

int main(void) {
    struct state state = { .count = 0 };
    sw_app app = {
        .name = "counter",
        .draw = draw,
        .state = &state,
    };
    return sw_run(&app);
}
