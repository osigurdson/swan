/* One reader: tick reads RAM, and draw shows the percentage and a bar. */
#include "swan-system.h"
#include "swan.h"
#include <stdio.h>

struct ram {
    struct swansys_memory memory;
    bool ready;
};

static bool tick(sw_io *io, void *data) {
    (void)io;
    struct ram *r = data;
    struct swansys_memory next;

    if (!swansys_read_memory(&next))
        return false;
    /* Only the whole percentage is shown, so only that can cause a redraw. */
    if (r->ready && (int)next.percent == (int)r->memory.percent)
        return false;
    r->memory = next;
    r->ready = true;
    return true;
}

static void draw(sw_ui *ui, void *data) {
    struct ram *r = data;
    char text[32] = "RAM --";

    if (r->ready)
        snprintf(text, sizeof text, "RAM %.0f%%", r->memory.percent);
    sw_div(ui, sw_s.h_full, sw_s.items.center, sw_s.justify.center,
           sw_s.gap(2)) {
        sw_label(ui, text, sw_s.text.lg, sw_s.font.bold);
        sw_progress(ui, r->memory.percent, sw_s.w_px(200));
    }
}

static void start(sw_io *io, void *data) {
    (void)data;
    sw_every(io, 1000, tick);
}

int main(void) {
    struct ram ram = { 0 };
    sw_app app = {
        .name = "memory",
        .width = 240,
        .height = 120,
        .state = &ram,
        .draw = draw,
        .start = start,
    };

    return sw_run(&app);
}
