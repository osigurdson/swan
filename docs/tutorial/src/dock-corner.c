/* A clock in the corner of the screen. A click shows the date below it. */
#include "swan.h"
#include <string.h>
#include <time.h>

struct corner {
    char time[16];
    char date[32];
};

static bool tick(sw_io *io, void *data) {
    (void)io;
    struct corner *c = data;
    struct corner next = { 0 };
    time_t now = time(NULL);
    struct tm *tm = localtime(&now);

    strftime(next.time, sizeof next.time, "%H:%M", tm);
    strftime(next.date, sizeof next.date, "%A %e %B", tm);
    if (memcmp(&next, c, sizeof next) == 0)
        return false;
    *c = next;
    return true;
}

static void draw(sw_ui *ui, void *data) {
    struct corner *c = data;
    bool *open = sw_state(ui, bool);

    sw_div(ui, sw_s.items.end) {
        if (sw_btn(ui, c->time, sw_s.rounded.full))
            *open = !*open;
        if (*open) {
            sw_div(ui, sw_s.p(3), sw_s.rounded.lg, sw_s.bg.base_200) {
                sw_label(ui, c->date);
            }
        }
    }
}

static void start(sw_io *io, void *data) {
    (void)data;
    sw_dock(io, SW_DOCK_TOP_RIGHT);
    sw_io_every(io, 1000, tick);
}

int main(void) {
    struct corner state = { 0 };
    sw_app app = {
        .name = "dock-corner",
        .width = 240, /* room for the date, too */
        .height = 100,
        .style = SW_STYLE(sw_s.p(2), sw_s.bg.transparent),
        .state = &state,
        .draw = draw,
        .start = start,
    };

    return sw_run(&app);
}
