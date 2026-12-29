/* Buttons, progress bars, icons, a graph and waveforms. */
#include "swan-icons.h"
#include "swan.h"
#include <math.h>

#define BARS 24
#define SAMPLES 800

struct widgets {
    float history[BARS]; /* 0 to 100 */
    float wave[SAMPLES]; /* -1 to 1 */
};

static void draw(sw_ui *ui, void *data) {
    struct widgets *w = data;

    sw_div(ui, sw_s.flex_row, sw_s.items.center) {
        sw_btn(ui, "Small", sw_s.sm, sw_s.primary);
        sw_btn(ui, "Default", sw_s.secondary);
        sw_btn(ui, "Large", sw_s.lg, sw_s.accent);
        sw_btn(ui, "Outline", sw_s.outline);
        sw_btn(ui, "Ghost", sw_s.ghost);
    }
    sw_progress(ui, 35, sw_s.sm, sw_s.w_full);
    sw_progress(ui, 60, sw_s.w_full);
    sw_progress(ui, 85, sw_s.lg, sw_s.w_full, sw_s.bg.warning);

    sw_div(ui, sw_s.flex_row, sw_s.items.center) {
        swc_icon(ui, swc_icon_wifi);
        swc_icon(ui, swc_icon_battery_full, sw_s.text.success);
        swc_icon(ui, swc_icon_battery_low, sw_s.text.warning);
        swc_icon(ui, swc_icon_bell_off, sw_s.text.muted);
    }
    sw_div(ui, sw_s.flex_row) {
        swc_graph(ui, w->history, BARS, sw_s.flex_1, sw_s.h(12));
        swc_waveform(ui, w->wave, SAMPLES, sw_s.flex_1, sw_s.h(12),
                     sw_s.bg.accent);
    }
    swc_waveform(ui, w->wave, SAMPLES, sw_s.dotted, sw_s.filled, sw_s.w_full,
                 sw_s.h(12));
}

int main(void) {
    static struct widgets state;

    for (int i = 0; i < BARS; i++) {
        state.history[i] = 50 + 45 * sinf(i * 0.45f);
    }
    for (int i = 0; i < SAMPLES; i++) {
        state.wave[i] = sinf(i * 0.09f) * sinf(i * 0.008f);
    }

    sw_app app = {
        .name = "widgets",
        .width = 440,
        .height = 280,
        .state = &state,
        .draw = draw,
    };

    return sw_run(&app);
}
