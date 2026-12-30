/* Live memory use, with a minute of history drawn as a graph. */
#include "swan-system.h"
#include "swan.h"
#include <stdio.h>
#include <string.h>

#define HISTORY 60

struct meter {
    float used; /* percent */
    char text[48];
    float history[HISTORY]; /* oldest first */
    bool paused;
};

static bool tick(sw_io *io, void *data) {
    (void)io;
    struct meter *m = data;
    struct sw_sys_memory memory;

    if (m->paused || !sw_sys_read_memory(&memory)) {
        return false;
    }
    m->used = memory.percent;
    snprintf(m->text, sizeof m->text, "%.1f / %.1f GiB",
             memory.used_kib / 1048576.0, memory.total_kib / 1048576.0);

    /* Scroll left by one and add the new sample on the right. */
    memmove(m->history, m->history + 1,
            sizeof m->history - sizeof m->history[0]);
    m->history[HISTORY - 1] = m->used;
    return true;
}

static void draw(sw_ui *ui, void *data) {
    struct meter *m = data;

    sw_div(ui, sw_s.flex_row, sw_s.items.center) {
        sw_label(ui, "Memory", sw_s.font.bold);
        sw_label(ui, m->text, sw_s.text.muted);
        sw_spacer(ui);
        if (sw_btn(ui, m->paused ? "Resume" : "Pause", sw_s.sm, sw_s.ghost)) {
            m->paused = !m->paused;
        }
    }
    sw_progress(ui, m->used, sw_s.w_full,
                m->used > 85 ? sw_s.bg.error : sw_s.bg.primary);
    sw_graph(ui, m->history, HISTORY, sw_s.w_full, sw_s.grow(1));
}

static void start(sw_io *io, void *data) {
    (void)data;
    sw_io_every(io, 1000, tick);
}

int main(void) {
    struct meter meter = { 0 };
    sw_app app = {
        .name = "meter",
        .width = 360,
        .height = 160,
        .state = &meter,
        .draw = draw,
        .start = start,
    };

    return sw_run(&app);
}
