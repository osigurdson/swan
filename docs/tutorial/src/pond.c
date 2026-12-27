#include "swan.h"

struct pond {
    float x[8], y[8], time[8];
    int next, rings;
};

SW_SHADER(pond,
    float4 main(SwanFragment f, pond s) {
        float light = 0.4;
        for (int i = 0; i < 8; i++) {
            float d = distance(f.at, float2(s.x[i], s.y[i]));
            float edge = d - 0.4 * s.time[i];
            float fade = exp(-6.0 * abs(edge) - 0.5 * s.time[i]);
            light += 0.4 * sin(s.rings * edge) * fade;
        }
        return float4(f.theme.glow(light), 1);
    }
);

static bool tick(void *data) {
    struct pond *s = data;
    for (int i = 0; i < 8; i++)
        s->time[i] += 0.033f;
    return true;
}

static void draw(sw_ui *ui, void *data) {
    struct pond *s = data;
    sw_pointer p;

    sw_shader_data(ui, pond, s, sw_s.flex_1, sw_s.rounded.xl,
                   sw_s.pointer(&p));
    if (p.clicked) {
        s->x[s->next] = (2 * p.x - p.w) / p.h;
        s->y[s->next] = (2 * p.y - p.h) / p.h;
        s->time[s->next] = 0;
        s->next = (s->next + 1) % 8;
    }
    sw_div(ui, sw_s.flex_row, sw_s.items.center) {
        sw_label(ui, "Rings");
        sw_range(ui, &s->rings, sw_s.flex_1);
        if (sw_btn(ui, "Theme", sw_s.sm))
            sw_next_theme(ui);
    }
}

int main(void) {
    struct pond pond = {
        .rings = 30,
        .time = {9, 9, 9, 9, 9, 9, 9, 9}, /* calm at the start */
    };
    sw_app app = {
        .name = "pond",
        .width = 480,
        .height = 320,
        .state = &pond,
        .draw = draw,
        .poll = tick,
        .poll_ms = 33,
    };

    return sw_run(&app);
}
