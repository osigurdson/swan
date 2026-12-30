/* A bar at the top of the screen: the CPU, the time and the battery.
 *
 * sw_dock in start makes it one. It has no size, so it is as wide as the screen
 * and as thick as its content, and other windows keep clear of it. If it grew
 * taller they would all move, so a click on the battery makes that wider.
 * SWAN_MONITOR=DP-3 picks the monitor. */
#include "swan-icons.h"
#include "swan-system.h"
#include "swan.h"
#include <stdio.h>
#include <string.h>
#include <time.h>

#define HISTORY 30

struct bar {
    struct sw_sys_cpu cpu;
    float history[HISTORY]; /* percent, oldest first */
    char clock[32];
    struct sw_sys_battery_info battery;
};

static bool read_cpu(sw_io *io, void *data) {
    struct bar *b = data;
    (void)io;
    if (!sw_sys_read_cpu(&b->cpu) || !b->cpu.ready)
        return false;
    memmove(b->history, b->history + 1,
            sizeof b->history - sizeof b->history[0]);
    b->history[HISTORY - 1] = b->cpu.percent;
    return true;
}

/* Draw again only when the minute has changed. */
static bool read_clock(sw_io *io, void *data) {
    struct bar *b = data;
    char clock[sizeof b->clock];
    time_t now = time(NULL);
    (void)io;
    strftime(clock, sizeof clock, "%a %d %b  %H:%M", localtime(&now));
    if (strcmp(clock, b->clock) == 0)
        return false;
    strcpy(b->clock, clock);
    return true;
}

static bool read_battery(sw_io *io, void *data) {
    struct bar *b = data;
    (void)io;
    sw_sys_read_battery(&b->battery); /* -1 percent without one */
    return true;
}

static void draw_battery(sw_ui *ui, const struct sw_sys_battery_info *b) {
    bool *open = sw_state(ui, bool);
    sw_pointer p;
    char text[48];

    if (b->percent < 0)
        return;
    /* As tall as the bar, so that a click at the very top of the screen is on
     * it too. */
    sw_div(ui, sw_s.flex_row, sw_s.items.center, sw_s.gap(1), sw_s.px(2),
           sw_s.h_full, sw_s.pointer(&p)) {
        snprintf(text, sizeof text, *open ? "%d%%, %.1f W" : "%d%%", b->percent,
                 (double)b->watts);
        sw_icon(ui, b->plugged ? sw_icon_battery_charging : sw_icon_battery,
                sw_s.sm);
        sw_label(ui, text, sw_s.whitespace_nowrap);
    }
    if (p.clicked)
        *open = !*open;
}

static void draw(sw_ui *ui, void *data) {
    struct bar *b = data;

    sw_div(ui, sw_s.flex_row, sw_s.items.center, sw_s.h(8)) {
        sw_div(ui, sw_s.flex_row, sw_s.items.center, sw_s.px(2)) {
            sw_label(ui, "CPU");
            sw_graph(ui, b->history, HISTORY, sw_s.w_px(120), sw_s.h(5),
                     sw_s.bg.primary);
        }
        sw_spacer(ui);
        sw_label(ui, b->clock);
        draw_battery(ui, &b->battery);
    }
}

static void start(sw_io *io, void *data) {
    (void)data;
    sw_dock(io, SW_DOCK_TOP);
    sw_io_every(io, 1000, read_clock);
    sw_io_every(io, 2000, read_cpu);
    sw_io_every(io, 30000, read_battery);
    sw_io_watch_devices(io, "power_supply", read_battery);
}

int main(void) {
    struct bar bar = { .battery.percent = -1 };

    return sw_run(&(sw_app){
        .name = "bar",
        .state = &bar,
        .draw = draw,
        .start = start,
        .style = sw_s.p(0),
    });
}
