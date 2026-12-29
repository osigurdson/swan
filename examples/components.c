/* Every control and component that comes with swan. */
#include "swan-icons.h"
#include "swan.h"
#include <math.h>
#include <stdio.h>

struct state {
    bool wifi, updates, dark, more;
    int size, volume, tab, guests;
    float x, y;
    char name[32], note[200];
    float load[24], sound[400];
};

/* What a browser has too. */
static void controls(sw_ui *ui, struct state *s) {
    sw_div(ui, sw_s.flex_row, sw_s.items.center) {
        sw_btn(ui, "Save", sw_s.primary, sw_s.icon(swc_icon_save));
        sw_btn(ui, "Cancel");
        sw_btn(ui, "", sw_s.icon(swc_icon_trash_2), sw_s.ghost);
    }
    sw_checkbox(ui, "Use Wi-Fi", &s->wifi);
    sw_checkbox(ui, "Update by itself", &s->updates, sw_s.success);
    sw_checkbox(ui, "Not for you", &s->updates, sw_s.disabled(true));
    sw_div(ui, sw_s.flex_row, sw_s.gap(4)) {
        sw_radio(ui, "Small", &s->size, 0);
        sw_radio(ui, "Medium", &s->size, 1);
        sw_radio(ui, "Large", &s->size, 2);
    }
    sw_input(ui, s->name, sizeof s->name, sw_s.w_full);
    sw_textarea(ui, s->note, sizeof s->note, sw_s.h(14));
    sw_range(ui, &s->volume, sw_s.w_full);
    sw_progress(ui, (float)s->volume, sw_s.w_full);
}

/* What a component library adds: to use... */
static void inputs(sw_ui *ui, struct state *s) {
    swc_toggle(ui, "Dark mode", &s->dark);
    swc_divider(ui, "");
    sw_div(ui, sw_s.flex_row, sw_s.items.center) {
        sw_label(ui, "Guests");
        sw_spacer(ui);
        swc_stepper(ui, &s->guests, 1, 8, 1, sw_s.sm);
    }
    swc_pad(ui, &s->x, &s->y, sw_s.w_full);
    if (swc_collapse(ui, "More", &s->more)) {
        swc_toggle(ui, "One", &s->wifi, sw_s.sm);
        swc_toggle(ui, "Two", &s->updates, sw_s.sm, sw_s.accent);
    }
}

/* ...and to show things. */
static void displays(sw_ui *ui, struct state *s) {
    sw_div(ui, sw_s.flex_row, sw_s.items.center) {
        swc_badge(ui, "New", sw_s.primary);
        swc_badge(ui, "3");
        swc_badge(ui, "Beta", sw_s.warning, sw_s.outline);
        sw_spacer(ui);
        swc_icon(ui, swc_icon_wifi, sw_s.text.success);
        swc_icon(ui, swc_icon_bell_off, sw_s.text.muted);
        swc_icon(ui, swc_icon_battery_medium);
    }
    swc_alert(ui, "Saved", sw_s.success);
    sw_div(ui, sw_s.flex_row, sw_s.items.center, sw_s.gap(4)) {
        swc_radial_progress(ui, (float)s->volume);
        swc_stat(ui, "Downloads", "31K", "This month");
    }
    swc_divider(ui, "Load");
    swc_graph(ui, s->load, 24, sw_s.w_full, sw_s.h(8));
    swc_waveform(ui, s->sound, 400, sw_s.w_full, sw_s.h(8));
}

static void draw(sw_ui *ui, void *data) {
    static const char *const names[] = { "Controls", "Inputs", "Displays" };
    struct state *s = data;

    /* One at a time, or side by side in a wide window. */
    if (sw_sm(ui)) {
        sw_div(ui, sw_s.grid_cols(3), sw_s.gap(6), sw_s.p(2)) {
            sw_div(ui)
                controls(ui, s);
            sw_div(ui)
                inputs(ui, s);
            sw_div(ui)
                displays(ui, s);
        }
        return;
    }
    swc_tabs(ui, names, 3, &s->tab);
    if (s->tab == 0)
        controls(ui, s);
    else if (s->tab == 1)
        inputs(ui, s);
    else
        displays(ui, s);
}

int main(void) {
    static struct state state = {
        .wifi = true,
        .dark = true,
        .more = true,
        .size = 1,
        .volume = 64,
        .guests = 2,
        .x = 0.3f,
        .y = 0.6f,
        .name = "Swan",
        .note = "Lines that are\ntoo long wrap.",
    };
    for (int i = 0; i < 24; i++)
        state.load[i] = 50 + 40 * sinf((float)i / 3);
    for (int i = 0; i < 400; i++)
        state.sound[i] = sinf((float)i / 4) * sinf((float)i / 60);
    sw_app app = {
        .width = 300,
        .height = 384,
        .state = &state,
        .draw = draw,
    };
    return sw_run(&app);
}
