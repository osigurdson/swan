#include "swan.h"
#include <stdio.h>

struct counter {
    int clicks;
};

static void draw(sw_ui *ui, void *data) {
    struct counter *c = data;
    char btn_text[32];

    snprintf(btn_text, sizeof btn_text, "Clicked %d", c->clicks);
    sw_div(ui, sw_s.items.start) {
        sw_label(ui, "Hello, watch mode!");
        float f = "hello";
        if (sw_btn(ui, btn_text)) {
            c->clicks++;
        }
    }
}

int main(void) {
    struct counter counter = { .clicks = 0 };
    sw_app app = {
        .width = 240,
        .height = 160,
        .state = &counter,
        .draw = draw,
    };

    return sw_run(&app);
}
