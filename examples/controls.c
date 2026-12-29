/* Controls to drag: a range, and two of our own drawn with sw_space.
 * Turn the wheel over the bars, and click the card with any button. */
#include "swan.h"
#include <stdio.h>

struct state {
    int volume, dial;
    float x, y; /* 0 to 1, from the lower left */
    const char *did;
    sw_pointer card;
};

static int within(int value, int low, int high) {
    return value < low ? low : value > high ? high : value;
}

/* Ten bars that light up to the value: click, drag or turn the wheel. */
static bool bars(sw_ui *ui, int *value, sw_style style) {
    int old = *value;
    sw_pointer p;
    sw_rect r = sw_space(ui, 280, 32, sw_s.pointer(&p), style);

    if (p.down && r.w > 0)
        *value = within((int)p.x * 100 / r.w, 0, 100);
    if (p.wheel_y != 0)
        *value = within(*value - (int)(p.wheel_y * 5), 0, 100);
    for (int i = 0; i < 10; i++) {
        int left = r.w * i / 10, right = r.w * (i + 1) / 10;
        int h = r.h * (5 + i) / 14;
        sw_fill(ui, (sw_rect){ left, r.h - h, right - left - 4, h }, 4,
                *value > i * 10 ? sw_c.accent
                : p.over        ? sw_c.neutral
                                : sw_c.base_300);
    }
    return *value != old;
}
/* So that it takes no styles, one or several, as sw_btn does. */
#define bars(...) bars_args(__VA_ARGS__, )
#define bars_args(ui, value, ...) bars(ui, value, SW_STYLE(__VA_ARGS__))

static float unit(float value) {
    return value < 0 ? 0 : value > 1 ? 1 : value;
}

/* A pad with a dot that follows the mouse both ways. x and y go from 0 to 1,
 * whatever size the pad is, with 0, 0 at the lower left. */
static bool pad(sw_ui *ui, float *x, float *y, sw_style style) {
    enum { DOT = 16 };
    float old_x = *x, old_y = *y;
    sw_pointer p;
    sw_rect r = sw_space(ui, 280, 96, sw_s.pointer(&p), sw_s.bg.base_300,
                         sw_s.rounded.lg, style);
    /* How far the dot can go and stay inside. */
    int across = r.w - DOT, down = r.h - DOT;

    if (p.down && across > 0 && down > 0) {
        *x = unit((p.x - DOT / 2.0f) / across);
        *y = 1 - unit((p.y - DOT / 2.0f) / down);
    }
    sw_fill(ui, (sw_rect){ *x * across, (1 - *y) * down, DOT, DOT }, DOT / 2,
            p.down ? sw_c.primary : sw_c.secondary);
    return *x != old_x || *y != old_y;
}
#define pad(...) pad_args(__VA_ARGS__, )
#define pad_args(ui, x, y, ...) pad(ui, x, y, SW_STYLE(__VA_ARGS__))

static void draw(sw_ui *ui, void *data) {
    struct state *s = data;
    char text[32];

    snprintf(text, sizeof text, "Volume %d", s->volume);
    sw_label(ui, text);
    sw_range(ui, &s->volume, sw_s.w_full);

    snprintf(text, sizeof text, "Bars %d", s->dial);
    sw_label(ui, text);
    bars(ui, &s->dial);
    sw_div(ui, sw_s.flex_row, sw_s.items.center) {
        pad(ui, &s->x, &s->y, sw_s.flex_1, sw_s.rounded.sm);
        sw_div(ui) {
            snprintf(text, sizeof text, "x %.2f", s->x);
            sw_label(ui, text);
            snprintf(text, sizeof text, "y %.2f", s->y);
            sw_label(ui, text);
        }
    }

    /* Any div can be clicked. Its pointer is in the state, so its colour
     * can follow the mouse. */
    sw_div(ui, sw_s.pointer(&s->card), sw_s.p(2), sw_s.rounded.lg,
           s->card.over ? sw_s.bg.base_300 : sw_s.bg.base_200) {
        sw_label(ui, s->did);
    }
    if (s->card.double_clicked)
        s->did = "Double click";
    else if (s->card.clicked)
        s->did = s->card.shift ? "Shift and click" : "Click";
    else if (s->card.right_clicked)
        s->did = "Right click";
    else if (s->card.middle_clicked)
        s->did = "Middle click";
}

int main(void) {
    struct state state = {
        .volume = 40,
        .dial = 60,
        .x = 0.3f,
        .y = 0.6f,
        .did = "Click this card",
    };
    sw_app app = {
        .width = 296,
        .height = 320,
        .state = &state,
        .draw = draw,
    };
    return sw_run(&app);
}
