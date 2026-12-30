/* Three lights that blink in turn, and a button that stops and starts them. */
#include "swan.h"
#include <time.h>

#define LIGHTS 3

struct blink {
    int lit; /* which light the clock says is lit */
    bool on;
};

/* Read the clock. Only report a change when the lit light moves on. */
static bool tick(sw_io *io, void *data) {
    (void)io;
    struct blink *blink = data;
    int lit = (int)(time(NULL) % LIGHTS);

    if (lit == blink->lit) {
        return false;
    }
    blink->lit = lit;
    return true;
}

static void light(sw_ui *ui, sw_color color) {
    sw_fill(ui, sw_space(ui, 32, 32), 0, color);
}

/* Draw the state. No clock reads here. */
static void draw(sw_ui *ui, void *data) {
    struct blink *blink = data;

    sw_div(ui, sw_s.flex_row, sw_s.items.center) {
        sw_label(ui, blink->on ? "Blinking" : "Stopped");
        for (int i = 0; i < LIGHTS; i++) {
            light(ui,
                  blink->on && blink->lit == i ? sw_c.warning : sw_c.base_300);
        }
        if (sw_btn(ui, blink->on ? "Stop" : "Start")) {
            blink->on = !blink->on;
        }
    }
}

static void start(sw_io *io, void *data) {
    (void)data;
    sw_io_every(io, 100, tick);
}

int main(void) {
    struct blink blink = { .on = true };
    sw_app app = {
        .name = "blink",
        .state = &blink,
        .draw = draw,
        .start = start,
    };

    return sw_run(&app);
}
