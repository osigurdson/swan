/* A clock: tick reads the time, draw shows it. */
#include "swan.h"
#include <string.h>
#include <time.h>

struct clock_state {
    char time[16];
    char date[32];
};

static bool tick(sw_io *io, void *data) {
    (void)io;
    struct clock_state *c = data;
    struct clock_state next = { 0 };
    time_t now = time(NULL);
    struct tm *tm = localtime(&now);

    strftime(next.time, sizeof next.time, "%H:%M:%S", tm);
    strftime(next.date, sizeof next.date, "%A %e %B", tm);
    if (memcmp(&next, c, sizeof next) == 0) {
        return false; /* nothing new: don't redraw */
    }
    *c = next;
    return true;
}

static void draw(sw_ui *ui, void *data) {
    struct clock_state *c = data;

    sw_div(ui, sw_s.h_full, sw_s.items.center, sw_s.justify.center,
           sw_s.gap(0.5)) {
        sw_label(ui, c->time, sw_s.text._2xl, sw_s.font.bold);
        sw_label(ui, c->date, sw_s.text.muted);
    }
}

static void start(sw_io *io, void *data) {
    (void)data;
    sw_io_every(io, 250, tick);
}

int main(void) {
    struct clock_state state = { 0 };
    sw_app app = {
        .name = "clock",
        .width = 240,
        .height = 80,
        .state = &state,
        .draw = draw,
        .start = start,
    };

    return sw_run(&app);
}
