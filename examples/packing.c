/* A weekend packing list. Only the middle column scrolls. */
#include "swan.h"
#include <stdio.h>

static const struct {
    const char *title;
    const char *items[6];
} groups[] = {
    { "Camp",
      { "Tent", "Groundsheet", "Sleeping bag", "Sleeping pad", "Camp pillow",
        "Headlamp" } },
    { "Clothing",
      { "Rain shell", "Warm layer", "Sun hat", "Dry socks", "Camp shoes",
        "Gloves" } },
    { "Kitchen", { "Stove", "Fuel", "Pot", "Mug", "Spoon", "Dish soap" } },
    { "Food and water",
      { "Breakfast", "Lunch", "Dinner", "Trail mix", "Water bottles",
        "Water filter" } },
    { "Trail",
      { "Map", "Compass", "First aid kit", "Sunscreen", "Bug spray",
        "Repair kit" } },
    { "Before leaving",
      { "Permit", "Keys", "Wallet", "Phone", "Power bank", "Trip plan" } },
};

enum { GROUPS = sizeof groups / sizeof *groups, TOTAL = GROUPS * 6 };

struct state {
    bool packed[TOTAL], remaining;
};

static void draw_item(sw_ui *ui, const char *name, bool *packed) {
    sw_div(ui, sw_s.flex_row, sw_s.bg.base_200, sw_s.rounded.md,
           sw_s.items.center, sw_s.px(3), sw_s.py(1.5)) {
        sw_label(ui, name, *packed ? sw_s.text.muted : sw_s.text.base_content);
        sw_spacer(ui);
        if (sw_btn(ui, *packed ? "Packed" : "Pack", sw_s.sm, sw_s.w(20),
                   *packed ? sw_s.success : sw_s.outline))
            *packed = !*packed;
    }
}

static void draw_group(sw_ui *ui, struct state *s, int g) {
    bool heading = true;
    for (int i = 0; i < 6; i++) {
        int k = 6 * g + i;
        if (s->remaining && s->packed[k])
            continue;
        if (heading) {
            sw_label(ui, groups[g].title, sw_s.font.bold, sw_s.p(2),
                     sw_s.text.primary);
            heading = false;
        }
        sw_key(ui, k) {
            draw_item(ui, groups[g].items[i], &s->packed[k]);
        }
    }
}

static void draw(sw_ui *ui, void *data) {
    struct state *s = data;
    int done = 0;
    for (int i = 0; i < TOTAL; i++)
        done += s->packed[i];

    char count[48];
    snprintf(count, sizeof count, "%d / %d packed", done, TOTAL);
    sw_div(ui, sw_s.flex_row, sw_s.items.center, sw_s.px(2), sw_s.py(1)) {
        sw_label(ui, "Weekend hike", sw_s.font.bold, sw_s.text.xl);
        sw_spacer(ui);
        sw_label(ui, count, sw_s.text.muted);
    }
    sw_progress(ui, 100.f * done / TOTAL, sw_s.w_full, sw_s.bg.success);

    sw_key(ui, s->remaining) {
        sw_div(ui, sw_s.overflow_y_auto, sw_s.flex_1, sw_s.gap(1)) {
            for (int g = 0; g < GROUPS; g++)
                draw_group(ui, s, g);
            if (done == TOTAL && s->remaining)
                sw_label(ui, "All packed!", sw_s.text.center, sw_s.p(6));
        }
    }
    sw_div(ui, sw_s.flex_row, sw_s.items.center, sw_s.px(1)) {
        snprintf(count, sizeof count, "%d left", TOTAL - done);
        sw_label(ui, count, sw_s.text.muted);
        sw_spacer(ui);
        if (sw_btn(ui, s->remaining ? "Show all" : "Hide packed"))
            s->remaining = !s->remaining;
    }
}

int main(void) {
    struct state state = {
        .packed = { [0] = true,
                    [2] = true,
                    [3] = true,
                    [8] = true,
                    [11] = true,
                    [18] = true },
    };
    return sw_run(&(sw_app){ .name = "Packing list",
                             .width = 380,
                             .height = 492,
                             .draw = draw,
                             .state = &state });
}
