/* A focus timer: 25 minutes of work, then a break. */
#include "swan.h"
#include <stdio.h>
#include <time.h>

#define WORK (25 * 60)

struct focus {
    bool running;
    int left; /* seconds */
    int sessions;
    time_t last;
};

static bool tick(sw_io *io, void *data) {
    (void)io;
    struct focus *f = data;
    time_t now = time(NULL);

    if (!f->running || now == f->last) {
        f->last = now;
        return false;
    }
    f->left -= (int)(now - f->last);
    f->last = now;
    if (f->left <= 0) {
        f->running = false;
        f->left = WORK;
        f->sessions++;
    }
    return true;
}

static void draw(sw_ui *ui, void *data) {
    struct focus *f = data;
    char clock[16], done[32];

    snprintf(clock, sizeof clock, "%02d:%02d", f->left / 60, f->left % 60);
    snprintf(done, sizeof done, "%d done today", f->sessions);

    sw_div(ui, sw_s.flex_row, sw_s.items.center) {
        sw_label(ui, "Focus", sw_s.text.lg, sw_s.font.bold);
        sw_spacer(ui);
        sw_label(ui, done, sw_s.text.muted);
    }

    sw_div(ui, sw_s.grow(1), sw_s.p(4), sw_s.items.center, sw_s.justify.center,
           sw_s.bg.base_200, sw_s.rounded.xl) {
        sw_label(ui, clock, sw_s.text._2xl, sw_s.font.bold);
        sw_progress(ui, 100.0f * (WORK - f->left) / WORK, sw_s.w(55),
                    sw_s.bg.accent);
    }

    sw_div(ui, sw_s.flex_row, sw_s.justify.end) {
        if (sw_btn(ui, "Reset", sw_s.ghost)) {
            f->running = false;
            f->left = WORK;
        }
        if (sw_btn(ui, f->running ? "Pause" : "Start", sw_s.primary)) {
            f->running = !f->running;
            f->last = time(NULL);
        }
    }
}

static void start(sw_io *io, void *data) {
    (void)data;
    sw_io_every(io, 250, tick);
}

int main(void) {
    struct focus focus = { .left = WORK - 7 * 60 - 18, .sessions = 3 };
    sw_app app = {
        .name = "focus",
        .width = 320,
        .height = 220,
        .state = &focus,
        .draw = draw,
        .start = start,
    };

    return sw_run(&app);
}
