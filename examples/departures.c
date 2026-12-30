/* Keep a selection attached to its route as the board rotates. */
#include "swan.h"
#include <stdio.h>

struct state {
    int first, watch;
};
/* Simulate a departure every three seconds. */
static bool tick(sw_io *io, void *data) {
    (void)io;
    struct state *s = data;
    s->first = (s->first + 1) % 4;
    return true;
}
static void draw(sw_ui *ui, void *data) {
    struct state *s = data;
    sw_label(ui, "East station", sw_s.text._2xl, sw_s.font.bold);

    const char *route[] = { "Harbour", "Market", "University", "Stadium" };
    for (int i = 0; i < 4; i++) {
        int id = (s->first + i) % 4;
        char label[64];
        snprintf(label, sizeof label, "%02d   %s", id + 10, route[id]);
        sw_key(ui, id) {
            sw_div(ui, sw_s.flex_row, sw_s.items.center, sw_s.bg.base_200,
                   sw_s.p_px(5), sw_s.rounded.lg) {
                sw_label(ui, label, sw_s.font.bold);
                sw_spacer(ui);
                sw_label(ui, i ? "Later" : "Now",
                         i ? sw_s.text.muted : sw_s.text.success);
                if (sw_btn(ui, id == s->watch ? "Watching" : "Watch",
                           sw_s.w(22.5), sw_s.sm,
                           id == s->watch ? sw_s.accent : sw_s.primary))
                    s->watch = id == s->watch ? -1 : id;
            }
        }
    }
}

static void start(sw_io *io, void *data) {
    (void)data;
    sw_io_every(io, 3000, tick);
}

int main(void) {
    struct state state = { .watch = 2 };
    sw_app app = {
        .name = "departures",
        .theme = "tokyo-night",
        .width = 360,
        .height = 218,
        .draw = draw,
        .state = &state,
        .start = start,
    };
    return sw_run(&app);
}
