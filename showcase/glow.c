#include "swan.h"
#include <math.h>

// clang-format off
SW_SHADER(glow,
    float4 main(SwanFragment f) {
        float d = distance(f.uv, float2(0.5));
        float radius = 0.36 + 0.14 * sin(2.0 * f.time);
        float intensity = exp(-3.0 * d * d / (radius * radius));
        return float4(f.theme.glow(intensity), smoothstep(0.005, 0.3, intensity));
    }
);
// clang-format on

struct player {
    float seconds;
    bool paused;
    uint32_t frame; /* for sw_s.cache */
};

static bool tick(void *state) {
    struct player *p = state;
    if (p->paused)
        return false;
    p->seconds += 1.0f / 60;
    p->frame++;
    return true;
}

static void controls(sw_ui *ui, struct player *p) {
    sw_div(ui, sw_s.flex_row, sw_s.items.center) {
        sw_label(ui, sw_theme_name(ui), sw_s.text.xl, sw_s.font.bold);
        sw_spacer(ui);
        if (sw_btn(ui, "Prev", sw_s.sm, sw_s.ghost))
            sw_prev_theme(ui);
        if (sw_btn(ui, "Next", sw_s.sm, sw_s.bg.secondary))
            sw_next_theme(ui);
    }
    sw_color palette[] = { SW_PRIMARY, SW_SECONDARY, SW_ACCENT,
                           SW_SUCCESS, SW_WARNING,   SW_ERROR };
    sw_div(ui, sw_s.flex_row, sw_s.gap(1)) {
        for (unsigned i = 0; i < sizeof palette / sizeof *palette; i++) {
            sw_div(ui, sw_s.flex_1, sw_s.h(6), sw_s.bg_color(palette[i]),
                   sw_s.rounded.md) {
            }
        }
    }
    sw_spacer(ui);
    sw_div(ui, sw_s.flex_row, sw_s.items.center, sw_s.justify.between) {
        sw_label(ui, "Pulse", sw_s.font.bold);
        sw_label(ui, p->paused ? "Paused" : "Playing", sw_s.text.muted,
                 sw_s.text.xs);
    }
    sw_div(ui, sw_s.cache(p->frame)) {
        sw_progress(ui, 50 + 50 * sinf(2.0f * p->seconds), sw_s.w_full,
                    sw_s.bg.accent);
    }
    sw_div(ui, sw_s.flex_row) {
        if (sw_btn(ui, p->paused ? "Resume" : "Pause", sw_s.flex_1,
                   sw_s.bg.primary)) {
            p->paused = !p->paused;
        }
        if (sw_btn(ui, "Reset", sw_s.flex_1, sw_s.outline)) {
            p->seconds = 0;
            p->frame++;
        }
    }
}

static void draw(sw_ui *ui, void *state) {
    struct player *p = state;
    sw_div(ui, sw_s.flex_row, sw_s.items.center) {
        sw_div(ui, sw_s.cache(p->frame), sw_s.bg.base_200, sw_s.rounded.xl) {
            sw_shader_at(ui, glow, p->seconds, sw_s.w(56), sw_s.h(56));
        }
        sw_div(ui, sw_s.cache(p->paused), sw_s.w(72), sw_s.h(56), sw_s.p(4),
               sw_s.gap(3), sw_s.bg.base_200, sw_s.rounded.xl) {
            controls(ui, p);
        }
    }
}

int main(void) {
    struct player player = { 0 };
    sw_app app = {
        .name = "glow",
        .draw = draw,
        .step = tick,
        .state = &player,
    };
    return sw_run(&app);
}
