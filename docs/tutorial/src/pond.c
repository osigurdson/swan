#include "swan.h"

struct pond {
    float x, y, dropped;
    int rings;
};

SW_SHADER(pond,
    float4 main(SwanFragment f, pond s) {
        float d = distance(f.at, float2(s.x, s.y));
        float age = f.time - s.dropped;
        float edge = d - 0.4 * age;
        float fade = exp(-6.0 * abs(edge) - 0.5 * age);
        float light = 0.4 + 0.4 * sin(s.rings * edge) * fade;
        return float4(f.theme.glow(light), 1);
    }
);

static void draw(sw_ui *ui, void *data) {
    struct pond *s = data;
    sw_pointer p;
    sw_shader(ui, pond, s, sw_s.flex_1, sw_s.rounded.xl,
              sw_s.pointer(&p));
    if (p.clicked) {
        s->x = (2 * p.x - p.w) / p.h;
        s->y = (2 * p.y - p.h) / p.h;
        s->dropped = sw_time(ui);
    }
    sw_div(ui, sw_s.flex_row, sw_s.items.center) {
        sw_label(ui, "Rings");
        sw_range(ui, &s->rings, sw_s.flex_1);
        if (sw_btn(ui, "Theme", sw_s.sm))
            sw_next_theme(ui);
    }
}

int main(void) {
    struct pond pond = {.dropped = -9, .rings = 30}; /* calm at first */
    sw_app app = {
        .name = "pond",
        .width = 480,
        .height = 320,
        .state = &pond,
        .draw = draw,
    };
    return sw_run(&app);
}
