/* Sparks in orbit, simulated and drawn on the GPU.
 *
 * Everything falls towards a well that follows the pointer, or wanders when
 * left alone. Hold the left button to push instead. tick counts the steps, and
 * the GPU catches up when swan draws. */
#include "swan.h"
#include <math.h>
#include <stdio.h>

struct world {
    float x, y; /* the well */
    float pull;
};

// clang-format off
SW_SHADER_PARTICLES(sparks, 60000,
    struct Particle { float2 at; float2 velocity; };

    // A disc, turning fast enough to stay up.
    Particle start(SwanStep s) {
        float r = 0.12 + 0.85 * sqrt(random(s.index, 0));
        float angle = 6.2831853 * random(s.index, 1);
        float2 out = float2(cos(angle), sin(angle));
        Particle p;
        p.at = r * out;
        p.velocity = float2(-out.y, out.x) * r * sqrt(0.35 / pow(r * r + 0.02, 1.5));
        return p;
    }

    void step(inout Particle p, SwanStep s, world w) {
        const float dt = 1.0 / 60.0;
        float2 d = float2(w.x, w.y) - p.at;
        p.velocity += dt * w.pull * d / pow(dot(d, d) + 0.02, 1.5);
        // Too fast loses energy, too far drifts back.
        float speed = length(p.velocity);
        p.velocity *= 1.0 - dt * 0.4 * max(speed - 1.6, 0.0);
        p.velocity -= dt * 0.6 * p.at * max(length(p.at) - s.aspect, 0.0);
        p.at += dt * p.velocity;
    }

    SwanSpot spot(Particle p) {
        return { p.at, 0.006, 0.3, length(p.velocity) / 2.0 };
    }

    // Slow sparks are primary, fast ones secondary, and crowds glow.
    float4 main(SwanFragment f, world w) {
        if (f.light == 0.0)
            return float4(f.theme.base100, 1);
        float3 slow = toOKLab(saturateColor(f.theme.primary, 0.4));
        float3 fast = toOKLab(saturateColor(f.theme.secondary, 0.4));
        float3 color = lerp(slow, fast, smoothstep(0.25, 0.75, f.tint));
        color = lerp(color, toOKLab(f.theme.glow(1.0)), 1.0 - exp(-0.35 * f.light));
        return float4(fromOKLab(lerp(toOKLab(f.theme.base100), color, 1.0 - exp(-2.5 * f.light))), 1);
    }
);
// clang-format on

struct sparks {
    uint32_t steps;
    bool paused, pointing, pushing;
    float pointer_x, pointer_y;
    struct world world;
};

static bool tick(void *data) {
    struct sparks *s = data;
    if (s->paused)
        return false;
    /* The well glides to the pointer, or along a slow figure of eight. */
    float t = (float)s->steps / 60;
    float x = s->pointing ? s->pointer_x : 0.5f * sinf(0.5f * t);
    float y = s->pointing ? s->pointer_y : 0.3f * sinf(t);
    s->world.x += (x - s->world.x) * 0.1f;
    s->world.y += (y - s->world.y) * 0.1f;
    s->world.pull = s->pushing ? -0.7f : 0.35f;
    s->steps++;
    return true;
}

static void draw(sw_ui *ui, void *data) {
    struct sparks *s = data;

    /* The scene fills the window, and the bar lies over it. */
    sw_pointer p;
    sw_shader_particles(ui, sparks, s->steps, &s->world, sw_s.absolute,
                        sw_s.inset(0), sw_s.pointer(&p));
    s->pointing = p.h > 0 && (p.over || p.down);
    s->pushing = p.down;
    if (s->pointing) {
        s->pointer_x = (2 * p.x - p.w) / p.h;
        s->pointer_y = (2 * p.y - p.h) / p.h;
    }

    sw_spacer(ui);
    sw_div(ui, sw_s.flex_row, sw_s.items.center, sw_s.p(2),
           sw_s.cache(s->paused), sw_s.bg.base_200, sw_s.bg_opacity(60),
           sw_s.rounded.lg) {
        sw_label(ui, "Move to pull, hold to push");
        sw_spacer(ui);
        if (sw_btn(ui, "Restart", sw_s.sm))
            *s = (struct sparks){ .world.pull = 0.35f };
        if (sw_btn(ui, s->paused ? "Play" : "Pause", sw_s.sm))
            s->paused = !s->paused;
        if (sw_btn(ui, sw_theme_name(ui), sw_s.sm, sw_s.outline))
            sw_next_theme(ui);
    }
}

int main(void) {
    struct sparks sparks = { .world.pull = 0.35f };
    sw_app app = {
        .name = "sparks",
        .width = 900,
        .height = 640,
        .state = &sparks,
        .draw = draw,
        .step = tick,
        .max_fps = 60,
    };
    return sw_run(&app);
}
