/* The finished panel: load on the left, the clock in the middle, battery on
 * the right. Everything in it comes from the earlier chapters. */
#define _POSIX_C_SOURCE 200809L
#include "swan-icons.h"
#include "swan.h"
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define HISTORY 30

struct panel {
    char clock[8];
    char load_text[16];
    float load[HISTORY]; /* percent of all cores, oldest first */
    int cores;
    int battery; /* percent, or -1 if there is none */
    bool charging;
};

static bool read_line(const char *path, char *line, int size) {
    FILE *f = fopen(path, "r");
    bool ok = f && fgets(line, size, f);

    if (f) {
        fclose(f);
    }
    return ok;
}

static bool tick(sw_io *io, void *data) {
    (void)io;
    struct panel *p = data;
    char line[128];
    float load = 0;
    time_t now = time(NULL);

    strftime(p->clock, sizeof p->clock, "%H:%M", localtime(&now));

    if (read_line("/proc/loadavg", line, sizeof line)) {
        sscanf(line, "%f", &load);
    }
    snprintf(p->load_text, sizeof p->load_text, "%.2f", load);
    memmove(p->load, p->load + 1, sizeof p->load - sizeof p->load[0]);
    p->load[HISTORY - 1] = 100.0f * load / p->cores;

    p->battery = -1;
    if (read_line("/sys/class/power_supply/BAT0/capacity", line, sizeof line)) {
        sscanf(line, "%d", &p->battery);
    }
    p->charging =
        read_line("/sys/class/power_supply/BAT0/status", line, sizeof line) &&
        strncmp(line, "Charging", 8) == 0;
    return true; /* the graph scrolls on every sample */
}

static void draw(sw_ui *ui, void *data) {
    struct panel *p = data;
    char percent[16] = "AC";

    if (p->battery >= 0) {
        snprintf(percent, sizeof percent, "%d%%", p->battery);
    }

    sw_div(ui, sw_s.flex_row, sw_s.items.center, sw_s.px(2), sw_s.bg.base_200,
           sw_s.rounded.lg, sw_s.h_full) {
        sw_div(ui, sw_s.flex_row, sw_s.flex_1, sw_s.items.center) {
            swc_graph(ui, p->load, HISTORY, sw_s.w(22.5), sw_s.h(5));
            sw_label(ui, p->load_text, sw_s.text.muted, sw_s.text.xs);
        }
        sw_label(ui, p->clock, sw_s.font.bold);
        sw_div(ui, sw_s.flex_row, sw_s.flex_1, sw_s.justify.end,
               sw_s.items.center) {
            if (p->battery >= 0) {
                swc_icon(ui, p->charging       ? swc_icon_battery_charging
                             : p->battery < 30 ? swc_icon_battery_low
                                               : swc_icon_battery_full);
            }
            sw_label(ui, percent);
        }
    }
}

static void start(sw_io *io, void *data) {
    (void)data;
    sw_every(io, 1000, tick);
}

int main(void) {
    struct panel panel = { .battery = -1 };

    long cores = sysconf(_SC_NPROCESSORS_ONLN);
    panel.cores = cores > 0 ? (int)cores : 1;
    sw_app app = {
        .name = "panel",
        .width = 460,
        .height = 48,
        .state = &panel,
        .draw = draw,
        .start = start,
    };

    return sw_run(&app);
}
