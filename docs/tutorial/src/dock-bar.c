/* A bar at the top of the screen, with the clock from clock.c. */
#include "swan.h"
#include <string.h>
#include <time.h>

struct bar {
    char time[16];
    char date[32];
};

static bool tick(sw_io *io, void *data) {
    (void)io;
    struct bar *b = data;
    struct bar next = { 0 };
    time_t now = time(NULL);
    struct tm *tm = localtime(&now);

    strftime(next.time, sizeof next.time, "%H:%M", tm);
    strftime(next.date, sizeof next.date, "%A %e %B", tm);
    if (memcmp(&next, b, sizeof next) == 0)
        return false;
    *b = next;
    return true;
}

static void draw(sw_ui *ui, void *data) {
    struct bar *b = data;

    sw_div(ui, sw_s.flex_row, sw_s.items.center, sw_s.h(8), sw_s.px(3)) {
        sw_label(ui, b->date);
        sw_spacer(ui);
        sw_label(ui, b->time, sw_s.font.bold);
    }
}

static void start(sw_io *io, void *data) {
    (void)data;
    sw_dock(io, SW_DOCK_TOP);
    sw_io_every(io, 1000, tick);
}

int main(void) {
    struct bar state = { 0 };
    sw_app app = {
        .name = "dock-bar",
        .style = sw_s.p(0),
        .state = &state,
        .draw = draw,
        .start = start,
    };

    return sw_run(&app);
}
