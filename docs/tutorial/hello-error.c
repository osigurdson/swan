#include "swan.h"
#include <stdio.h>

static void draw(sw_ui *ui, void *data) {
    (void)data;
    int *clicks = sw_state(ui, int);
    char btn_text[32];

    snprintf(btn_text, sizeof btn_text, "Clicked %d", *clicks);
    sw_div(ui, sw_s.items.end) {
        sw_label(ui, "Hello, watch mode!");
        float f = "hello";
        if (sw_btn(ui, btn_text)) {
            *clicks += 1;
        }
    }
}

int main(void) {
    sw_app app = {
        .width = 240,
        .height = 160,
        .draw = draw,
    };

    return sw_run(&app);
}
