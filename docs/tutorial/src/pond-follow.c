#include "swan.h"

struct stone {
    float x, y;
};

SW_SHADER(pond,
    float4 main(SwanFragment f, stone s) {
        float d = distance(f.at, float2(s.x, s.y));
        float wave = sin(30.0 * d - 5.0 * f.time);
        float fade = exp(-1.5 * d);
        float light = 0.4 + 0.4 * wave * fade;
        return float4(f.theme.glow(light), 1);
    }
);

static void draw(sw_ui *ui, void *data) {
    struct stone *s = data;
    sw_pointer p;

    sw_shader(ui, pond, s, sw_s.flex_1, sw_s.pointer(&p));
    if (p.over) {
        s->x = (2 * p.x - p.w) / p.h;
        s->y = (2 * p.y - p.h) / p.h;
    }
}

int main(void) {
    struct stone stone = {0};
    sw_app app = {
        .name = "pond",
        .width = 320,
        .height = 240,
        .state = &stone,
        .draw = draw,
    };

    return sw_run(&app);
}
