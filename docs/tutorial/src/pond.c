#include "swan.h"

struct stone {
    float x, y;
    float time;
    int rings;
};

SW_SHADER(pond,
    float4 main(SwanFragment f, stone s) {
        float d = distance(f.at, float2(s.x, s.y));
        float wave = sin(s.rings * d - 5.0 * s.time);
        float fade = exp(-1.5 * d);
        float light = 0.4 + 0.4 * wave * fade;
        return float4(f.theme.glow(light), 1);
    }
);

static bool tick(void *data) {
    struct stone *s = data;
    s->time += 0.033f;
    return true;
}

static void draw(sw_ui *ui, void *data) {
    struct stone *s = data;
    sw_pointer p;

    sw_shader_data(ui, pond, s, sw_s.flex_1, sw_s.pointer(&p));
    if (p.over) {
        s->x = (2 * p.x - p.w) / p.h;
        s->y = (2 * p.y - p.h) / p.h;
    }
    sw_div(ui, sw_s.flex_row, sw_s.items.center) {
        sw_label(ui, "Rings");
        sw_range(ui, &s->rings, sw_s.flex_1);
        if (sw_btn(ui, "Theme", sw_s.sm))
            sw_next_theme(ui);
    }
}

int main(void) {
    struct stone stone = {.rings = 30};
    sw_app app = {
        .name = "pond",
        .width = 320,
        .height = 240,
        .state = &stone,
        .draw = draw,
        .poll = tick,
        .poll_ms = 33,
    };

    return sw_run(&app);
}
