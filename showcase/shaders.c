/* A scrolling gallery of live shaders.
 *
 * Each card holds a shader, drawn by the GPU on its own surface behind the
 * window. The column clips them as it scrolls and the badge on the first
 * card covers one, without copying any pixels. A card scrolled out of view
 * costs no GPU time. */
#include "swan.h"
#include <math.h>

// clang-format off
SW_SHADER(aurora,
    float4 main(SwanFragment f) {
        float light = 0;
        for (int i = 0; i < 4; i++) {
            float x = f.at.x * (1.0 + 0.3 * i) + 0.25 * f.time * (i % 2 == 1 ? 1.0 : -0.7);
            float curtain = 0.45 * sin(1.3 * x + i) + 0.2 * sin(2.9 * x - 0.4 * f.time);
            float d = f.at.y - curtain * 0.8 + 0.3;
            light += 0.45 * exp(-(d > 0 ? 9.0 : 1.8) * abs(d)) * (0.7 + 0.3 * sin(14.0 * x + i));
        }
        float3 color = mixOKLab(saturateColor(f.theme.success, 0.6), saturateColor(f.theme.secondary, 0.4), saturate(0.25 - 0.9 * f.at.y));
        return float4(mixOKLab(f.theme.base100, color, 1.0 - exp(-1.8 * light)), 1);
    }
);

// The nearest of nine drifting points decides each cell.
SW_SHADER(cells,
    float2 hash(float2 p) {
        return frac(sin(float2(dot(p, float2(127.1, 311.7)), dot(p, float2(269.5, 183.3)))) * 43758.5453);
    }
    float4 main(SwanFragment f) {
        float2 at = f.at * 2.6 + 20.0;
        float2 cell = floor(at);
        float first = 9, second = 9, id = 0;
        for (int y = -1; y <= 1; y++) for (int x = -1; x <= 1; x++) {
            float2 c = cell + float2(x, y);
            float2 h = hash(c);
            float d = distance(at, c + 0.5 + 0.38 * sin(f.time * 0.8 + 6.2831853 * h));
            if (d < first) { second = first; first = d; id = h.x; }
            else second = min(second, d);
        }
        float3 color = f.theme.bands(id + 0.03 * f.time);
        return float4(mixOKLab(f.theme.base300, color, smoothstep(0.02, 0.12, second - first) * (1.0 - 0.6 * first)), 1);
    }
);

// Ripples spread from the pointer, or from a point that wanders.
SW_SHADER(ripples,
    float4 main(SwanFragment f, pond w) {
        float d = distance(f.at, float2(w.x, w.y));
        float wave = sin(22.0 * d - 5.0 * w.time) * exp(-1.4 * d);
        float other = sin(16.0 * distance(f.at, float2(-0.9, 0.6)) - 3.0 * w.time) * 0.25;
        return float4(f.theme.glow(saturate(0.42 + 0.4 * (wave + other))), 1);
    }
);

SW_SHADER(blobs,
    float4 main(SwanFragment f) {
        float field = 0;
        float3 color = 0;
        for (int i = 0; i < 6; i++) {
            float t = 0.5 * f.time + 2.1 * i;
            float2 at = float2(1.1 * sin(0.9 * t + i), 0.6 * cos(1.3 * t));
            float pull = 0.05 / (dot(f.at - at, f.at - at) + 0.004);
            field += pull;
            color += pull * toOKLab(i % 2 == 1 ? f.theme.primary : f.theme.accent);
        }
        // See-through outside the blobs, so the card shows.
        return float4(fromOKLab(color / field), smoothstep(0.75, 0.95, field));
    }
);

SW_SHADER(stars,
    float4 main(SwanFragment f) {
        float light = 0;
        for (int i = 0; i < 5; i++) {
            float depth = frac(0.2 * i + 0.08 * f.time);
            float2 at = f.at * lerp(9.0, 0.6, depth) + 17.0 * i;
            float2 h = frac(sin(float2(dot(floor(at), float2(12.9, 78.2)), dot(floor(at), float2(39.3, 11.1)))) * 43758.5);
            float d = length(frac(at) - 0.25 - 0.5 * h);
            light += smoothstep(0.09, 0.0, d) * sin(3.1415927 * depth) * step(0.45, h.x);
        }
        return float4(mixOKLab(f.theme.base300, f.theme.baseContent, saturate(light)), 1);
    }
);

SW_SHADER(tunnel,
    float4 main(SwanFragment f) {
        float r = length(f.at);
        float turn = atan2(f.at.y, f.at.x) / 6.2831853;
        float depth = 0.35 / max(r, 0.02) + 0.5 * f.time;
        float3 color = f.theme.bands(0.5 * depth + turn + 0.05 * sin(6.2831853 * 6.0 * turn));
        return float4(mixOKLab(f.theme.base300, color, smoothstep(0.0, 0.7, r)), 1);
    }
);
// clang-format on

struct pond {
    float x, y, time;
};

struct gallery {
    int ticks;
    bool paused;
    struct pond pond;
};

static bool tick(void *data) {
    struct gallery *g = data;
    if (g->paused)
        return false;
    g->ticks++;
    return true;
}

static void caption(sw_ui *ui, const char *name, const char *about) {
    sw_label(ui, name, sw_s.font.bold);
    sw_label(ui, about, sw_s.text.sm, sw_s.text.muted);
}

/* A label over the drawing above it. */
static void badge(sw_ui *ui, const char *text) {
    int w = sw_text_width(ui, text) + 20, h = sw_text_height(ui) + 10;
    sw_space(ui, 0, 0);
    sw_fill(ui, (sw_rect){ 12, -h - 20, w, h }, h / 2, sw_c.primary);
    sw_text(ui, 22, -h - 15, text, sw_c.primary_content);
}

#define CARD sw_s.p(3), sw_s.gap(2), sw_s.bg.base_200, sw_s.rounded.lg
#define HALF sw_s.flex_1, CARD
#define PICTURE sw_s.w_full, sw_s.h(56)

static void draw(sw_ui *ui, void *data) {
    struct gallery *g = data;
    float t = (float)g->ticks / 60;

    sw_div(ui, sw_s.flex_row, sw_s.items.center) {
        sw_label(ui, "Shaders", sw_s.text.lg, sw_s.font.bold);
        sw_spacer(ui);
        if (sw_btn(ui, g->paused ? "Play" : "Pause", sw_s.sm))
            g->paused = !g->paused;
        if (sw_btn(ui, sw_theme_name(ui), sw_s.sm, sw_s.outline))
            sw_next_theme(ui);
    }
    sw_div(ui, sw_s.flex_1, sw_s.gap(3), sw_s.overflow_y_auto) {
        sw_div(ui, CARD) {
            sw_shader_at(ui, aurora, t, sw_s.w_full, sw_s.h(72));
            badge(ui, "Live");
            caption(ui, "Aurora", "Four curtains of light");
        }
        sw_div(ui, sw_s.flex_row, sw_s.gap(3)) {
            sw_div(ui, HALF) {
                sw_shader_at(ui, cells, t, PICTURE);
                caption(ui, "Cells", "Drifting points claim space");
            }
            sw_div(ui, HALF) {
                sw_pointer p;
                sw_shader(ui, ripples, &g->pond, PICTURE, sw_s.pointer(&p));
                g->pond.time = t;
                g->pond.x = 0.7f * sinf(0.6f * t);
                g->pond.y = 0.4f * cosf(0.8f * t);
                if (p.over) {
                    g->pond.x = (2 * p.x - p.w) / p.h;
                    g->pond.y = (2 * p.y - p.h) / p.h;
                }
                caption(ui, "Ripples", "Follow the pointer");
            }
        }
        sw_div(ui, sw_s.flex_row, sw_s.gap(3)) {
            sw_div(ui, HALF) {
                sw_shader_at(ui, blobs, t, PICTURE);
                caption(ui, "Blobs", "See-through, over the card");
            }
            sw_div(ui, HALF) {
                sw_shader_at(ui, stars, t, PICTURE);
                caption(ui, "Stars", "Five layers flying past");
            }
        }
        sw_div(ui, CARD) {
            sw_shader_at(ui, tunnel, t, sw_s.w_full, sw_s.h(72));
            caption(ui, "Tunnel", "The theme's bands, wrapped round");
        }
    }
}

int main(void) {
    struct gallery gallery = { 0 };
    sw_app app = {
        .name = "shaders",
        .width = 760,
        .height = 640,
        .state = &gallery,
        .draw = draw,
        .step = tick,
        .max_fps = 60,
    };
    return sw_run(&app);
}
