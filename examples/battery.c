/* Two components of this app's own.
 *
 * battery_icon picks one of the icons in swan-icons.h, and its colour.
 * clock_pill claims a space with sw_space and draws in it. The _argb calls take
 * raw colours, for a pill that looks the same in every theme. */
#include "swan-icons.h"
#include "swan-system.h"
#include "swan.h"
#include <stdio.h>
#include <string.h>
#include <time.h>

struct battery {
    int percent; /* -1 if there's no battery */
    bool charging;
    const char *power; /* what the charger is doing */
    char clock[8];
};

/* Report a change only when something shown on screen changed. */
static bool read_battery(sw_io *io, void *data) {
    (void)io;
    struct battery *b = data;
    struct sw_sys_battery_info info;
    sw_sys_read_battery(&info);
    bool charging = info.charging || info.full;

    const char *power = info.charging      ? "charging"
                        : info.full        ? "full"
                        : info.percent < 0 ? ""
                        : info.discharging || !info.plugged
                            ? "discharging"
                            : "plugged in, not charging";

    if (b->percent == info.percent && b->charging == charging &&
        b->power == power) {
        return false;
    }
    b->percent = info.percent;
    b->charging = charging;
    b->power = power;
    return true;
}

static bool read_clock(sw_io *io, void *data) {
    (void)io;
    struct battery *b = data;
    char clock[sizeof b->clock];
    time_t now = time(NULL);

    strftime(clock, sizeof clock, "%H:%M", localtime(&now));
    if (strcmp(clock, b->clock) == 0) {
        return false;
    }
    strcpy(b->clock, clock);
    return true;
}

/* The icon and the colour that suit the level. */
static void battery_icon(sw_ui *ui, int percent, bool charging) {
    const char *icon = charging       ? sw_icon_battery_charging
                       : percent < 0  ? sw_icon_battery
                       : percent < 15 ? sw_icon_battery_warning
                       : percent < 40 ? sw_icon_battery_low
                       : percent < 80 ? sw_icon_battery_medium
                                      : sw_icon_battery_full;
    sw_style color = charging       ? sw_s.text.success
                     : percent < 0  ? sw_s.text.muted
                     : percent < 15 ? sw_s.text.error
                     : percent < 30 ? sw_s.text.warning
                                    : sw_s.text.base_content;

    sw_icon(ui, icon, color);
}

/* Drawn by hand: the Waybar clock pill. The battery level fills it from
 * the bottom, clipped to the pill's shape, with the time on top. */
static void clock_pill(sw_ui *ui, const char *text, int percent,
                       bool charging) {
    sw_rect space = sw_space(ui, 64, SW_ROW_HEIGHT);
    sw_rect pill = { space.x, space.y + 2, space.w, space.h - 4 };
    int radius = pill.h / 2;
    uint32_t level = 0xb240444d;

    if (charging) {
        level = 0xb23b4941;
    } else if (percent >= 0 && percent < 15) {
        level = 0xb2be3a44;
    } else if (percent >= 0 && percent < 30) {
        level = 0xb2c8b42d;
    }

    sw_fill_argb(ui, pill, radius, 0xb22c2c32);
    if (percent > 0) {
        int height = pill.h * percent / 100;
        sw_rect fill = { pill.x, pill.y + pill.h - height, pill.w, height };
        sw_clip(ui, pill, radius) {
            sw_fill_argb(ui, fill, 0, level);
        }
    }
    sw_text_argb(ui, pill.x + (pill.w - sw_text_width(ui, text)) / 2,
                 pill.y + (pill.h - sw_text_height(ui)) / 2, text, 0xfffafafa);
}

static void draw(sw_ui *ui, void *data) {
    struct battery *b = data;
    char percent[16];

    if (b->percent < 0) {
        snprintf(percent, sizeof percent, "no battery");
    } else {
        snprintf(percent, sizeof percent, "%d%%", b->percent);
    }

    sw_div(ui, sw_s.flex_row, sw_s.items.center) {
        sw_label(ui, "This laptop");
        battery_icon(ui, b->percent, b->charging);
        sw_label(ui, percent);
        sw_label(ui, b->power, sw_s.text.muted);
    }

    sw_div(ui, sw_s.flex_row, sw_s.items.center) {
        sw_label(ui, "Levels     ");
        battery_icon(ui, 100, false);
        battery_icon(ui, 67, false);
        battery_icon(ui, 25, false);
        battery_icon(ui, 10, false);
        battery_icon(ui, 40, true);
    }

    sw_div(ui, sw_s.flex_row, sw_s.items.center) {
        sw_label(ui, "Custom     ");
        clock_pill(ui, b->clock, b->percent, b->charging);
        clock_pill(ui, "12:34", 67, false);
        clock_pill(ui, "12:34", 20, false);
        clock_pill(ui, "12:34", 10, false);
    }
}

static void start(sw_io *io, void *data) {
    (void)data;
    sw_io_every(io, 1000, read_clock);
    /* The kernel reports the charger straight away. Not every battery
     * reports each percent, so check now and then too. */
    sw_io_watch_devices(io, "power_supply", read_battery);
    sw_io_every(io, 30000, read_battery);
}

int main(void) {
    struct battery battery = { .percent = -1, .power = "" };
    sw_app app = {
        .name = "battery",
        .width = 420,
        .height = 128,
        .state = &battery,
        .draw = draw,
        .start = start,
    };

    return sw_run(&app);
}
