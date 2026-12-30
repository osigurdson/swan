/* CPU usage sampled ten times a second (sw_io_every), drawn as a scrolling
 * graph. The graph is a custom component built from sw_space and sw_fill. */
#include "swan-system.h"
#include "swan.h"
#include <stdio.h>
#include <string.h>

#define SAMPLES 64

struct cpu {
    struct sw_sys_cpu counters;
    float history[SAMPLES]; /* 0..1, oldest first */
    unsigned long count;    /* samples taken */
};

/* Every 100 ms: take a sample and scroll the history. */
static bool tick(sw_io *io, void *data) {
    (void)io;
    struct cpu *cpu = data;
    if (!sw_sys_read_cpu(&cpu->counters) || !cpu->counters.ready)
        return false;
    float usage = cpu->counters.percent / 100;
    memmove(cpu->history, cpu->history + 1,
            sizeof cpu->history - sizeof cpu->history[0]);
    cpu->history[SAMPLES - 1] = usage;
    cpu->count++;
    return true;
}

/* A custom component: a bar per sample, newest on the right. */
static void graph(sw_ui *ui, const float *history, int count) {
    enum { BAR = 4, GAP = 1, HEIGHT = 64 };
    sw_rect r = sw_space(ui, count * (BAR + GAP) + 8, HEIGHT);

    sw_fill_argb(ui, r, 8, 0xff2c2c32);
    for (int i = 0; i < count; i++) {
        int h = (int)(history[i] * (HEIGHT - 8) + 0.5f);
        if (h < 1) {
            h = 1;
        }
        uint32_t colour = history[i] > 0.8f   ? 0xffe06c75
                          : history[i] > 0.5f ? 0xffe5c07b
                                              : 0xff8fbcbb;
        sw_fill_argb(
            ui,
            (sw_rect){ r.x + 4 + i * (BAR + GAP), r.y + r.h - 4 - h, BAR, h },
            1, colour);
    }
}

static void draw(sw_ui *ui, void *data) {
    struct cpu *cpu = data;
    char text[48];

    if (cpu->count)
        snprintf(text, sizeof text, "CPU %5.1f%%   sample %lu",
                 cpu->history[SAMPLES - 1] * 100, cpu->count);
    else
        strcpy(text, "CPU   Sampling...");
    sw_label(ui, text);
    graph(ui, cpu->history, SAMPLES);
}

static void start(sw_io *io, void *data) {
    (void)data;
    sw_io_every(io, 100, tick);
}

int main(void) {
    struct cpu cpu = { 0 };
    sw_app app = {
        .name = "cpu",
        .width = 360,
        .height = 128,
        .state = &cpu,
        .draw = draw,
        .start = start,
    };

    return sw_run(&app);
}
