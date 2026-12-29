/* Two components of our own: a fixed-size pill and a stretching marker bar. */
#include "swan.h"

struct pill {
    int percent; /* how full the pill is */
};

/* Fixed size: claim space, then draw inside it. */
static void clock_pill(sw_ui *ui, const char *text, int percent) {
    sw_rect r = sw_space(ui, 72, 28);
    int height = r.h * percent / 100;
    sw_rect level = { r.x, r.y + r.h - height, r.w, height };

    sw_fill(ui, r, r.h / 2, sw_c.base_300);

    sw_clip(ui, r, r.h / 2) {
        sw_fill(ui, level, 0, sw_c.neutral);
    }

    sw_text(ui, r.x + (r.w - sw_text_width(ui, text)) / 2,
            r.y + (r.h - sw_text_height(ui)) / 2, text, sw_c.base_content);
}

/* Any size: swan calls this after layout, in physical pixels. */
static void paint_marker(const sw_canvas *c, const void *data, size_t bytes) {
    const float *at = data; /* 0 to 1 */
    (void)bytes;
    int x = (int)(*at * (c->width - 4));

    sw_canvas_fill(c, (sw_rect){ 0, c->height / 2, c->width, 1 }, c->content);
    sw_canvas_fill(c, (sw_rect){ x, 0, 4, c->height }, c->color);
}

static void marker(sw_ui *ui, float at) {
    sw_drawing drawing = {
        .width = 80,
        .height = 16,
        .paint = paint_marker,
        .data = &at, /* copied straight away, so a local is fine */
        .bytes = sizeof at,
    };

    sw_custom(ui, &drawing, sw_s.w_full, sw_s.bg.primary);
}

static void draw(sw_ui *ui, void *data) {
    struct pill *p = data;

    sw_div(ui, sw_s.flex_row, sw_s.items.center) {
        clock_pill(ui, "14:05", p->percent);
        if (sw_btn(ui, "-", sw_s.sm) && p->percent >= 10) {
            p->percent -= 10;
        }
        if (sw_btn(ui, "+", sw_s.sm) && p->percent <= 90) {
            p->percent += 10;
        }
    }
    marker(ui, p->percent / 100.0f);
}

int main(void) {
    struct pill pill = { .percent = 60 };
    sw_app app = {
        .name = "pill",
        .width = 260,
        .height = 76,
        .state = &pill,
        .draw = draw,
    };

    return sw_run(&app);
}
