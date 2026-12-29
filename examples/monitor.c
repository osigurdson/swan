/* A small system monitor: CPU and memory, and a minute of CPU history.
 *
 * tick reads /proc once a second; draw only shows the state. Try it in
 * another theme: SWAN_THEME=light swan run monitor */
#include "swan-system.h"
#include "swan.h"
#include <stdio.h>
#include <string.h>

#define HISTORY 60

struct monitor {
    float cpu, mem; /* percent */
    char cpu_text[16], mem_text[32];
    float history[HISTORY]; /* percent, oldest first */
    struct swansys_cpu counters;
    bool paused;
};

static bool tick(sw_io *io, void *data) {
    (void)io;
    struct monitor *m = data;
    if (m->paused)
        return false;
    if (swansys_read_cpu(&m->counters) && m->counters.ready) {
        m->cpu = m->counters.percent;
        snprintf(m->cpu_text, sizeof m->cpu_text, "%.0f%%", m->cpu);
    } else {
        m->cpu = 0;
        strcpy(m->cpu_text, "--");
    }
    struct swansys_memory mem;
    if (swansys_read_memory(&mem)) {
        m->mem = mem.percent;
        snprintf(m->mem_text, sizeof m->mem_text, "%.1f / %.1f GiB",
                 mem.used_kib / 1048576.0, mem.total_kib / 1048576.0);
    } else {
        m->mem = 0;
        strcpy(m->mem_text, "--");
    }
    memmove(m->history, m->history + 1,
            sizeof m->history - sizeof m->history[0]);
    m->history[HISTORY - 1] = m->cpu;
    return true;
}

/* A card: name and value on top, a bar underneath. */
static void meter(sw_ui *ui, const char *name, float percent,
                  const char *value) {
    sw_div(ui, sw_s.flex_1, sw_s.p(3), sw_s.bg.base_200, sw_s.rounded.lg) {
        sw_div(ui, sw_s.flex_row, sw_s.justify.between) {
            sw_label(ui, name, sw_s.font.bold);
            sw_label(ui, value, sw_s.text.muted, sw_s.whitespace_nowrap);
        }
        sw_progress(ui, percent, sw_s.w_full,
                    percent > 85 ? sw_s.bg.error : sw_s.bg.primary);
    }
}

static void draw(sw_ui *ui, void *data) {
    struct monitor *m = data;

    sw_div(ui, sw_s.flex_row, sw_s.items.center) {
        sw_label(ui, "System", sw_s.text.lg, sw_s.font.bold);
        sw_spacer(ui);
        if (sw_btn(ui, m->paused ? "Resume" : "Pause", sw_s.ghost, sw_s.sm)) {
            m->paused = !m->paused;
        }
    }

    sw_div(ui, sw_s.flex_row) {
        meter(ui, "CPU", m->cpu, m->cpu_text);
        meter(ui, "Memory", m->mem, m->mem_text);
    }

    sw_div(ui, sw_s.grow(1), sw_s.p(3), sw_s.bg.base_200, sw_s.rounded.lg) {
        sw_label(ui, "CPU, last minute", sw_s.text.muted, sw_s.text.xs);
        swc_graph(ui, m->history, HISTORY, sw_s.w_full, sw_s.grow(1),
                  sw_s.bg.primary);
    }
}

static void start(sw_io *io, void *data) {
    (void)data;
    sw_every(io, 1000, tick);
}

int main(void) {
    struct monitor monitor = { 0 };
    sw_app app = {
        .name = "monitor",
        .width = 420,
        .height = 260,
        .state = &monitor,
        .draw = draw,
        .start = start,
    };

    return sw_run(&app);
}
