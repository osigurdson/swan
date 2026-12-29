#include "swan-system.h"
#include "swan.h"
#include <stdio.h>

struct readings {
    struct swansys_cpu cpu;
    struct swansys_memory ram;
    bool have_ram;
};

static bool tick(sw_io *io, void *data) {
    (void)io;
    struct readings *r = data;
    swansys_read_cpu(&r->cpu);
    r->have_ram = swansys_read_memory(&r->ram);
    return true;
}

static void draw(sw_ui *ui, void *data) {
    struct readings *r = data;
    char cpu[24] = "CPU --", ram[24] = "RAM --";
    if (r->cpu.ready)
        snprintf(cpu, sizeof cpu, "CPU %.0f%%", r->cpu.percent);
    if (r->have_ram)
        snprintf(ram, sizeof ram, "RAM %.0f%%", r->ram.percent);
    sw_div(ui, sw_s.flex_row, sw_s.justify.between) {
        sw_label(ui, cpu, sw_s.text.primary);
        sw_label(ui, ram, sw_s.text.accent);
    }
}

static void start(sw_io *io, void *data) {
    (void)data;
    sw_every(io, 1000, tick);
}

int main(void) {
    struct readings state = { 0 };
    sw_app app = {
        .name = "readings",
        .width = 180,
        .height = 36,
        .state = &state,
        .draw = draw,
        .start = start,
    };
    return sw_run(&app);
}
