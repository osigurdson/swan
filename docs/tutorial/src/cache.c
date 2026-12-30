/* A fast counter beside a part of the window that rarely changes. */
#include "swan.h"
#include <stdio.h>

struct cache {
    unsigned ticks;
    int level;
    uint32_t ticks_version, level_version; /* bump when contents change */
};

static bool tick(sw_io *io, void *data) {
    (void)io;
    struct cache *c = data;

    c->ticks++;
    c->ticks_version++;
    return true;
}

static void draw(sw_ui *ui, void *data) {
    struct cache *c = data;
    char ticks[32], level[32];

    snprintf(ticks, sizeof ticks, "tick %u", c->ticks);
    snprintf(level, sizeof level, "level %d%%", c->level);

    sw_div(ui, sw_s.cache(c->level_version), sw_s.p(2), sw_s.bg.base_200) {
        sw_label(ui, level);
        sw_progress(ui, c->level, sw_s.w_full);
        if (sw_btn(ui, "Raise", sw_s.sm)) {
            c->level = (c->level + 10) % 110;
            c->level_version++;
        }
    }
    sw_div(ui, sw_s.flex_row, sw_s.cache(c->ticks_version), sw_s.p(2),
           sw_s.bg.base_200) {
        sw_label(ui, ticks);
    }
}

static void start(sw_io *io, void *data) {
    (void)data;
    sw_io_every(io, 100, tick);
}

int main(void) {
    struct cache cache = { .level = 40 };
    sw_app app = {
        .name = "cache",
        .width = 280,
        .height = 160,
        .state = &cache,
        .draw = draw,
        .start = start,
    };

    return sw_run(&app);
}
