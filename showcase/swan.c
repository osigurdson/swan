/* The swan from the book's cover, folded from glass and set on a lake.
 *
 * The logo's six facets each lie on a plane, mirrored to make the far side,
 * so it is the logo from the front and a paper bird from anywhere else. The
 * shader traces every pixel into them, and again off the water. The pointer
 * carries a lamp. Drag to walk around it, and click or press Space to
 * scatter the facets, which fold back up. */
#include "swan.h"
#include <math.h>

#define FACETS 6

/* What the shader needs. */
struct lake {
    float time;
    float yaw, pitch;     /* where the camera stands */
    float lamp_x, lamp_y; /* on screen, like f.at */
    float splash;         /* seconds since the facets scattered */
    float open[6];        /* each facet: 0 in place, 1 scattered */
};

// clang-format off
SW_SHADER(swan,
    // The logo, 250 of its units to 1, with y up from the waterline. Corners
    // run anticlockwise, and the wing and body repeat one to make four.
    static const float2 corners[24] = {
        float2(0.536, 1.608), float2(0.596, 1.364), float2(1.024, 1.252), float2(0.770, 1.548),
        float2(0.496, 1.592), float2(0.256, 1.338), float2(0.517, 1.164), float2(0.548, 1.366),
        float2(0.248, 1.296), float2(0.643, 0.052), float2(0.913, 0.520), float2(0.518, 1.120),
        float2(-0.704, 1.064), float2(-0.226, 0.164), float2(0.356, 0.742), float2(0.356, 0.742),
        float2(0.382, 0.696), float2(-0.348, -0.034), float2(0.604, 0.003), float2(0.604, 0.003),
        float2(-0.414, -0.020), float2(-0.262, 0.124), float2(-0.502, 0.558), float2(-1.022, 0.491)
    };
    // How far each facet stands out from the middle: x + y * at.x + z * at.y.
    static const float3 folds[6] = {
        float3(0.333, -0.250, -0.061), float3(0.193, 0.141, -0.133), float3(0.620, -0.463, -0.332),
        float3(0.209, -0.427, 0.084), float3(0.237, 0.072, -0.237), float3(0.283, 0.206, -0.107)
    };
    // The middle of each facet, and how far its corners reach.
    static const float3 middles[6] = {
        float3(0.73, 1.44, 0.37), float3(0.45, 1.37, 0.25), float3(0.58, 0.75, 0.73),
        float3(-0.19, 0.66, 0.68), float3(0.21, 0.22, 0.64), float3(-0.55, 0.29, 0.53)
    };

    // In the nord theme these are the logo's own colours.
    float3 facetColor(SwanTheme theme, int i) {
        if (i < 3) return i == 0 ? theme.primary : i == 1 ? theme.accent : theme.secondary;
        return i == 3 ? theme.info : i == 4 ? theme.neutral : theme.base300;
    }

    // Mixing in OKLab is slow, so main does it once for every ray.
    struct Paint { float3 night, lamp; SwanTheme theme; };

    float3 turn(float3 v, float3 axis, float angle) {
        float c = cos(angle);
        return v * c + cross(axis, v) * sin(angle) + axis * dot(axis, v) * (1.0 - c);
    }

    // The sky, with a moon that stays behind the swan.
    float3 sky(Paint paint, lake v, float3 d) {
        float3 ahead = float3(-sin(v.yaw), 0, cos(v.yaw));
        float3 color = lerp(paint.night, paint.theme.primary, 0.25 * exp(-9.0 * abs(d.y)));
        float depth = dot(d, ahead);
        if (depth > 0.0) {
            float2 at = float2(dot(d, float3(ahead.z, 0, -ahead.x)), d.y) / depth - float2(0.0, 0.085);
            float r = length(at);
            color = lerp(color, paint.theme.secondary, 0.2 * smoothstep(0.1845, 0.1815, r) + 0.12 * exp(-9.0 * max(r - 0.18, 0.0)));
        }
        return color;
    }

    // A ray and the lamp, as one facet sees them when it lies in its place.
    struct View { float3 o, d, lamp; };

    View enter(lake v, int i, float side, float3 o, float3 d, float3 lamp) {
        // Near and far sides are the same facets with z flipped.
        float3 flip = float3(1, 1, side);
        View w = { o * flip, d * flip, lamp * flip };
        float open = v.open[i];
        if (abs(open) > 0.0005) {
            // Move the ray into the facet, rather than the facet.
            float2 at = middles[i].xy;
            float3 middle = float3(at, folds[i].x + dot(folds[i].yz, at));
            float3 away = float3(0.8 * at.x, 0.8 * at.y - 0.11, 0.45 + 0.12 * i);
            float3 axis = normalize(float3(sin(2.4 * i + 1.0), cos(1.7 * i), sin(1.1 * i)));
            float angle = -open * (2.2 + 0.5 * i);
            float3 from = middle + away * open;
            w.o = turn(w.o - from, axis, angle) + middle;
            w.lamp = turn(w.lamp - from, axis, angle) + middle;
            w.d = turn(w.d, axis, angle);
        }
        return w;
    }

    struct Hit { float t, cover, inside, side; float2 out; int facet; };

    float3 shade(Paint paint, lake v, Hit hit, float3 o, float3 d, float3 lamp) {
        View w = enter(v, hit.facet, hit.side, o, d, lamp);
        d = w.d;
        float3 n = normalize(float3(-folds[hit.facet].yz, 1));
        if (dot(n, d) > 0.0) n = -n;

        // A bevel along the edges catches the lamp.
        float bevel = smoothstep(0.028, 0.004, hit.inside);
        float3 m = normalize(n + 0.9 * bevel * float3(hit.out, 0));
        float3 to = w.lamp - (w.o + hit.t * d);
        float near = 1.0 / (1.0 + 0.9 * dot(to, to));
        to = normalize(to);
        float facing = dot(m, to);
        // Glass passes some of the light that falls on its far side.
        float lit = max(facing, -0.45 * facing);
        float shine = pow(saturate(dot(reflect(d, m), to)), 36.0);
        float rim = pow(1.0 - abs(dot(d, m)), 3.0);

        float3 color = facetColor(paint.theme, hit.facet);
        float3 c = color * (0.84 + 0.8 * lit * near + 0.14 * dot(m, float3(-0.3, 0.8, -0.5)));
        c += paint.lamp * near * (0.5 * shine + 0.3 * bevel * saturate(facing));
        return lerp(c, paint.lamp, 0.22 * rim + 0.05 * bevel);
    }

    // The facets and the lamp along a ray, over the colour behind them. pixel
    // is the width of a pixel one unit away.
    float3 trace(Paint paint, lake v, float3 o, float3 d, float pixel, float3 lamp, float furthest, float3 color) {
        Hit none = { 1e9, 0, 0, 0, float2(0.0), 0 };
        Hit first = none;
        Hit second = none;
        // Most rays pass well clear of the swan, even with its facets scattered.
        float3 centre = float3(0, 0.75, 0);
        float reach = 1.35 + 1.6 * max(max(max(v.open[0], v.open[1]), max(v.open[2], v.open[3])), max(v.open[4], v.open[5]));
        bool close = distance(centre, o + max(dot(centre - o, d), 0.0) * d) < reach;
        for (int j = 0; j < 12 && close; j++) {
            int i = j % 6;
            float side = j < 6 ? -1.0 : 1.0;
            View w = enter(v, i, side, o, d, lamp);
            float3 fold = folds[i];
            float t = (fold.x + dot(fold.yz, w.o.xy) - w.o.z) / (w.d.z - dot(fold.yz, w.d.xy));
            if (!(t > 0.0 && t < furthest && t < second.t)) continue;
            float2 p = w.o.xy + t * w.d.xy;
            if (distance(p, middles[i].xy) > middles[i].z) continue;

            float edge = -1e9;
            float2 out = float2(0.0);
            float2 c = corners[4 * i + 3];
            for (int k = 0; k < 4; k++) {
                float2 next = corners[4 * i + k];
                float2 e = next - c;
                float2 n = float2(e.y, -e.x) / max(length(e), 1e-6);
                float far = dot(e, e) > 0.0 ? dot(n, p - c) : -1e9;
                if (far > edge) { edge = far; out = n; }
                c = next;
            }
            // How much the edge distance changes across a pixel, however the
            // facet is turned.
            float3 n = float3(-fold.yz, 1);
            float soft = t * pixel * length(float3(out, 0) - n * dot(w.d.xy, out) / dot(w.d, n));
            float cover = saturate(0.5 - edge / max(soft, 1e-6));
            if (cover <= 0.0) continue;

            Hit hit = { t, 0.94 * cover, -edge, side, out, i };
            if (t < first.t) { second = first; first = hit; }
            else second = hit;
        }
        if (second.cover > 0.0) color = lerp(color, shade(paint, v, second, o, d, lamp), second.cover);
        if (first.cover > 0.0) color = lerp(color, shade(paint, v, first, o, d, lamp), first.cover);

        // The lamp, unless a facet hides it.
        float t = dot(lamp - o, d);
        if (t > 0.0 && t < furthest) {
            float r = distance(lamp, o + t * d);
            float hidden = t > first.t ? 1.0 - 0.8 * first.cover : 1.0;
            float glow = smoothstep(0.034, 0.022, r) + 0.45 * exp(-13.0 * r) + 0.1 * exp(-3.5 * r);
            color = lerp(color, paint.lamp, saturate(glow) * hidden);
        }
        return color;
    }

    // The slope of the water: a breeze, rings from the hull, and a splash.
    float2 waves(float2 p, lake v) {
        float2 slope = float2(0.0);
        for (int i = 0; i < 5; i++) {
            float angle = 1.1 + 1.9 * i;
            float2 way = float2(cos(angle), sin(angle));
            float k = 5.0 + 3.7 * i;
            slope += way * cos(k * dot(way, p) + (1.0 + 0.45 * i) * v.time + 2.0 * i) * 0.016;
        }
        float2 hull = p * float2(0.8, 1.5);
        float r = max(length(hull), 0.01);
        slope += hull / r * cos(20.0 * r - 2.2 * v.time) * 0.05 * exp(-1.7 * r);
        float front = r - 1.3 * v.splash;
        slope += hull / r * cos(24.0 * front) * 0.3 * exp(-7.0 * front * front - 1.3 * v.splash);
        return slope;
    }

    float4 main(SwanFragment f, lake v) {
        float3 ahead = float3(-sin(v.yaw) * cos(v.pitch), -sin(v.pitch), cos(v.yaw) * cos(v.pitch));
        float3 right = float3(cos(v.yaw), 0, sin(v.yaw));
        float3 up = cross(ahead, right);
        float3 o = float3(0, 0.5, 0) - 5.0 * ahead;
        // Narrow windows step back to keep the whole swan in view.
        float zoom = 3.7 * min(1.0, f.size.x / f.size.y / 1.15);
        float3 d = normalize(ahead * zoom + right * f.at.x - up * f.at.y);
        float pixel = 2.0 / f.size.y / zoom;

        float3 lamp = o + 4.2 * (ahead + (right * v.lamp_x - up * v.lamp_y) / zoom);
        lamp.y = max(lamp.y, 0.08);

        // The swan bobs, so move the rest of the world the other way.
        float3 bob = float3(0, 0.012 * sin(1.3 * v.time) - 0.01, 0);
        float water = d.y < 0.0 ? -o.y / d.y : 1e9;
        float surface = toOKLab(f.theme.base100).x;
        Paint paint;
        paint.theme = f.theme;
        // Dark themes get a night a little darker than the window.
        paint.night = surface < 0.6 ? darken(f.theme.base100, 0.07) : f.theme.base100;
        paint.lamp = mixOKLab(f.theme.warning, float3(1.0), 0.45);
        float3 behind;
        if (d.y < 0.0) {
            float3 p = o + water * d;
            float2 slope = waves(p.xz, v) / (1.0 + 0.02 * water * water);
            float3 n = normalize(float3(-slope.x, 1, -slope.y));
            float3 r = reflect(d, n);
            r.y = abs(r.y);
            float3 mirrored = trace(paint, v, p - bob, r, pixel * 2.0, lamp - bob, 1e9, sky(paint, v, r));
            float3 deep = lerp(paint.night, f.theme.info, 0.12);
            float grazing = pow(1.0 - saturate(-dot(d, n)), 3.0);
            behind = lerp(deep, mirrored, 0.35 + 0.5 * grazing);
        } else {
            behind = sky(paint, v, d);
        }
        float3 color = trace(paint, v, o - bob, d, pixel, lamp - bob, water, behind);
        return float4(color, 1);
    }
);
// clang-format on

struct pond {
    struct lake lake;
    float speed[FACETS]; /* how fast each facet opens */
    float yaw, pitch;    /* where the camera is heading */
    uint32_t ticks;
    int scattered; /* ticks until the facets start to fold */
    bool paused, pointing;
    float pointer_x, pointer_y;
};

static void scatter(struct pond *p) {
    p->scattered = 70;
    p->lake.splash = 0;
    p->paused = false;
}

static bool tick(void *data) {
    struct pond *p = data;
    struct lake *l = &p->lake;
    const float dt = 1.0f / 60;

    if (p->paused)
        return false;
    float t = l->time = (float)++p->ticks * dt;
    l->splash += dt;

    /* Springs, let go from the tail forward so the swan folds in order. */
    if (p->scattered > -8 * FACETS)
        p->scattered--;
    for (int i = 0; i < FACETS; i++) {
        float target = p->scattered > -8 * (FACETS - 1 - i);
        p->speed[i] += dt * (45 * (target - l->open[i]) - 9 * p->speed[i]);
        l->open[i] += dt * p->speed[i];
    }

    /* Left alone, the camera sways and the lamp wanders. */
    l->yaw += (p->yaw + 0.3f * sinf(0.35f * t) - l->yaw) * 0.12f;
    l->pitch += (p->pitch - l->pitch) * 0.12f;
    float x = p->pointing ? p->pointer_x : 0.85f * sinf(0.5f * t + 0.6f);
    float y = p->pointing ? p->pointer_y : -0.3f + 0.25f * sinf(0.8f * t);
    l->lamp_x += (x - l->lamp_x) * 0.15f;
    l->lamp_y += (y - l->lamp_y) * 0.15f;
    return true;
}

static void steer(struct pond *p, const sw_pointer *pointer) {
    p->pointing = pointer->h > 0 && (pointer->over || pointer->down);
    if (!p->pointing)
        return;
    p->pointer_x = (2 * pointer->x - pointer->w) / pointer->h;
    p->pointer_y = (2 * pointer->y - pointer->h) / pointer->h;
    p->yaw -= 3 * pointer->dx / pointer->h;
    p->pitch += 1.5f * pointer->dy / pointer->h;
    p->pitch = fminf(1.2f, fmaxf(0.04f, p->pitch));
    if (pointer->clicked)
        scatter(p);
}

static void draw(sw_ui *ui, void *data) {
    struct pond *p = data;

    sw_pointer pointer;
    sw_shader(ui, swan, &p->lake, sw_s.grow(1), sw_s.pointer(&pointer));
    steer(p, &pointer);
    if (sw_shortcut(ui, "space"))
        scatter(p);

    sw_div(ui, sw_s.flex_row, sw_s.items.center) {
        sw_label(ui, "Drag to turn, click to scatter", sw_s.text.muted);
        sw_spacer(ui);
        if (sw_btn(ui, p->paused ? "Play" : "Pause", sw_s.sm))
            p->paused = !p->paused;
        if (sw_btn(ui, sw_theme_name(ui), sw_s.sm, sw_s.outline))
            sw_next_theme(ui);
    }
}

int main(void) {
    struct pond pond = {
        .lake = { .pitch = 0.06f, .splash = 60, .lamp_y = -0.3f },
        .pitch = 0.06f,
        .scattered = -8 * FACETS,
    };
    sw_app app = {
        .name = "swan",
        .width = 900,
        .height = 720,
        .theme = "nord", /* the logo's palette */
        .state = &pond,
        .draw = draw,
        .step = tick,
        .max_fps = 60,
    };
    return sw_run(&app);
}
