/* A Mandelbrot explorer: swan draws the controls, the GPU draws the set.
 *
 * The shader iterates every pixel and colours it from the theme, so
 * switching theme recolours the set. draw passes it the view as a struct.
 * Drag the set to pan and scroll to zoom around the pointer, or use WASD or
 * the arrows, Q and E. Space starts the tour and 1 to 4 pick a place.
 * Swan runs the shader again only when the view changes, so a still view
 * costs no GPU time. */
#include "swan.h"
#include <math.h>
#include <stdio.h>

/* Single-precision shaders run out of detail past this scale. */
#define DEEPEST 2e-5
#define WIDEST 2.0

/* What the shader needs. */
struct view {
    float x, y, scale; /* centre, and half the view's height */
    float phase;       /* colour cycling */
    int steps;
    int samples; /* across and down each pixel */
};

// clang-format off
SW_SHADER(mandelbrot,
    // The colour at c, in OKLab. scale is the size of a pixel.
    float3 escape(SwanTheme theme, view v, float2 c, float scale) {
        float3 surface = toOKLab(theme.base100);
        // The two largest solid areas have a formula, so skip the steps.
        float y2 = c.y * c.y;
        float q = (c.x - 0.25) * (c.x - 0.25) + y2;
        if (q * (q + c.x - 0.25) <= 0.25 * y2 || (c.x + 1.0) * (c.x + 1.0) + y2 <= 0.0625)
            return surface;

        float2 z = float2(0.0);
        float2 dz = float2(0.0); // how fast z moves as c does
        int n = 0;
        while (n < v.steps && dot(z, z) <= 256.0) {
            dz = 2.0 * float2(z.x * dz.x - z.y * dz.y, z.x * dz.y + z.y * dz.x) + float2(1.0, 0.0);
            z = float2(z.x * z.x - z.y * z.y, 2.0 * z.x * z.y) + c;
            n++;
        }
        if (n >= v.steps)
            return surface;

        // A smooth step count picks the band. Far away, fade to the background.
        float r = length(z);
        float s = max(float(n) - log2(log2(r * r)) + 4.0, 0.0);
        float3 color = toOKLab(theme.bands(sqrt(s) * 0.15 + v.phase));
        color = lerp(surface, color, smoothstep(1.0, 14.0, s));

        // Pixels to the edge of the set, which glows.
        float d = r * log(r) / max(length(dz), 1e-9) / scale;
        return lerp(color, toOKLab(theme.glow(0.9)), 0.55 * exp(-d / 0.8));
    }

    float4 main(SwanFragment f, view v) {
        float scale = 2.0 * v.scale / f.size.y;
        float3 sum = float3(0.0);
        for (int i = 0; i < v.samples * v.samples; i++) {
            float2 inside = (float2(i % v.samples, i / v.samples) + 0.5) / v.samples - 0.5;
            float2 at = ((f.uv - 0.5) * f.size + inside) * scale;
            sum += escape(f.theme, v, float2(v.x + at.x, v.y - at.y), scale);
        }
        return float4(fromOKLab(sum / (v.samples * v.samples)), 1);
    }
);
// clang-format on

struct place {
    const char *name;
    double x, y, scale;
};

static const struct place places[] = {
    { "Whole set", -0.6, 0.0, 1.3 },
    { "Seahorse valley", -0.7436, 0.1318, 0.02 },
    { "Elephant valley", 0.2925, 0.0149, 0.015 },
    { "Mini Mandelbrot", -1.7686, 0.0017, 0.012 },
};
#define PLACES (int)(sizeof places / sizeof *places)

/* The tour dives here, where detail lasts all the way down. */
static const double tour_x = -0.743643887037151, tour_y = 0.131825904205330;

struct fractal {
    double x, y, scale; /* centre, and half the view's height */
    int detail;         /* iterations, in steps of 64 */
    bool touring;
    double toured; /* seconds on tour */
    bool dragging, pointing;
    int move_x, move_y, zooming; /* keys held: -1, 0 or 1 */
    double pointer_x, pointer_y; /* the point under the pointer */
};

static void zoom(struct fractal *f, double by) {
    f->scale = fmin(WIDEST, fmax(DEEPEST, f->scale * by));
}

static void go(struct fractal *f, int place) {
    f->x = places[place].x;
    f->y = places[place].y;
    f->scale = places[place].scale;
    f->touring = false;
}

static bool tour(void *data) {
    struct fractal *f = data;
    const double dt = 1.0 / 60;

    if (f->move_x || f->move_y || f->zooming) {
        f->x += f->move_x * f->scale * dt;
        f->y += f->move_y * f->scale * dt;
        zoom(f, exp(-1.2 * f->zooming * dt));
        return true;
    }
    if (!f->touring)
        return false;
    f->toured += dt;
    /* Ease the centre in while zooming, then start again from the top. */
    double ease = 1 - exp(-1.87 * dt);
    f->x += (tour_x - f->x) * ease;
    f->y += (tour_y - f->y) * ease;
    f->scale *= exp(-0.92 * dt);
    if (f->scale < DEEPEST) {
        go(f, 0);
        f->touring = true;
    }
    return true;
}

static void heading(sw_ui *ui, const char *text) {
    sw_label(ui, text, sw_s.text.xs, sw_s.text.muted);
}

/* The view's height spans 2 * scale, and its y axis points up. */
static void steer(struct fractal *f, const sw_pointer *p) {
    f->dragging = p->down || p->right_down || p->middle_down;
    f->pointing = p->over && p->h > 0;
    if (!f->pointing && !f->dragging)
        return;
    double unit = 2 * f->scale / p->h;
    if (p->dx || p->dy) {
        f->x -= p->dx * unit;
        f->y += p->dy * unit;
        f->touring = false;
    }
    double across = p->x - p->w / 2, up = p->h / 2 - p->y;
    f->pointer_x = f->x + across * unit;
    f->pointer_y = f->y + up * unit;
    if (p->wheel_y) {
        /* Keep the point under the pointer where it is. */
        zoom(f, pow(1.2, p->wheel_y));
        unit = 2 * f->scale / p->h;
        f->x = f->pointer_x - across * unit;
        f->y = f->pointer_y - up * unit;
        f->touring = false;
    }
}

static int held(sw_ui *ui, const char *a, const char *b) {
    return sw_key_held(ui, a) || sw_key_held(ui, b);
}

/* tour moves the view while these are held. */
static void keys(sw_ui *ui, struct fractal *f) {
    f->move_x = held(ui, "d", "right") - held(ui, "a", "left");
    f->move_y = held(ui, "w", "up") - held(ui, "s", "down");
    f->zooming = sw_key_held(ui, "e") - sw_key_held(ui, "q");
    if (f->move_x || f->move_y || f->zooming)
        f->touring = false;
    else if (sw_shortcut(ui, "space"))
        f->touring = !f->touring;
    for (int i = 0; i < PLACES; i++)
        if (sw_shortcut(ui, (char[]){ (char)('1' + i), 0 }))
            go(f, i);
}

static void controls(sw_ui *ui, struct fractal *f) {
    char text[64];

    sw_label(ui, "Mandelbrot", sw_s.text.lg, sw_s.font.bold);

    heading(ui, "ZOOM");
    sw_div(ui, sw_s.flex_row, sw_s.items.center) {
        if (sw_btn(ui, "-", sw_s.flex_1, sw_s.disabled(f->scale >= WIDEST)))
            zoom(f, 2);
        if (sw_btn(ui, "+", sw_s.flex_1, sw_s.disabled(f->scale <= DEEPEST)))
            zoom(f, 0.5);
    }
    double times = places[0].scale / f->scale;
    snprintf(text, sizeof text, times < 10 ? "%.1fx" : "%.0fx", times);
    sw_label(ui, text, sw_s.text.sm);

    heading(ui, "MOVE");
    sw_div(ui, sw_s.flex_row, sw_s.justify.center) {
        if (sw_btn(ui, "Up", sw_s.sm, sw_s.w(16)))
            f->y += f->scale * 0.5;
    }
    sw_div(ui, sw_s.flex_row, sw_s.justify.center) {
        if (sw_btn(ui, "Left", sw_s.sm, sw_s.w(16)))
            f->x -= f->scale * 0.5;
        if (sw_btn(ui, "Right", sw_s.sm, sw_s.w(16)))
            f->x += f->scale * 0.5;
    }
    sw_div(ui, sw_s.flex_row, sw_s.justify.center) {
        if (sw_btn(ui, "Down", sw_s.sm, sw_s.w(16)))
            f->y -= f->scale * 0.5;
    }
    snprintf(text, sizeof text, "%.7f", f->x);
    sw_label(ui, text, sw_s.text.xs);
    snprintf(text, sizeof text, "%+.7fi", f->y);
    sw_label(ui, text, sw_s.text.xs);

    heading(ui, "DETAIL");
    sw_div(ui, sw_s.flex_row, sw_s.items.center) {
        if (sw_btn(ui, "-", sw_s.sm, sw_s.disabled(f->detail <= 1)))
            f->detail--;
        snprintf(text, sizeof text, "%d steps", f->detail * 64);
        sw_label(ui, text, sw_s.grow(1), sw_s.text.center, sw_s.text.sm);
        if (sw_btn(ui, "+", sw_s.sm, sw_s.disabled(f->detail >= 64)))
            f->detail++;
    }

    heading(ui, "PLACES");
    for (int i = 0; i < PLACES; i++)
        if (sw_btn(ui, places[i].name, sw_s.sm, sw_s.ghost, sw_s.text.left))
            go(f, i);

    sw_spacer(ui);
    if (f->pointing)
        snprintf(text, sizeof text, "%.5f %+.5fi", f->pointer_x, f->pointer_y);
    else
        snprintf(text, sizeof text, "WASD to move, Q E to zoom");
    sw_label(ui, text, sw_s.text.xs, sw_s.text.muted);
    if (sw_btn(ui, f->touring ? "Stop tour" : "Tour",
               f->touring ? sw_s.bg.accent : sw_s.bg.primary))
        f->touring = !f->touring;
    if (sw_btn(ui, sw_theme_name(ui), sw_s.outline))
        sw_next_theme(ui);
}

static void draw(sw_ui *ui, void *data) {
    struct fractal *f = data;

    sw_div(ui, sw_s.flex_row, sw_s.grow(1), sw_s.gap(4)) {
        sw_div(ui, sw_s.w(52), sw_s.p(3), sw_s.gap(2), sw_s.bg.base_200,
               sw_s.rounded.lg) {
            controls(ui, f);
        }
        struct view view = {
            .x = (float)f->x,
            .y = (float)f->y,
            .scale = (float)f->scale,
            .phase = (float)(f->toured / 13.2),
            .steps = f->detail * 64,
            /* Calm the finest detail, unless it's moving. */
            .samples = f->touring || f->dragging || f->move_x || f->move_y ||
                               f->zooming
                           ? 1
                           : 2,
        };
        /* Deeper views need more steps to show their edges. */
        if (f->touring)
            view.steps += (int)(40 * log2(places[0].scale / f->scale));
        sw_pointer pointer;
        sw_shader(ui, mandelbrot, &view, sw_s.grow(1), sw_s.pointer(&pointer));
        steer(f, &pointer);
        keys(ui, f);
    }
}

int main(void) {
    struct fractal fractal = { .detail = 4 };
    sw_app app = {
        .name = "fractal",
        .width = 760,
        .height = 640,
        .state = &fractal,
        .draw = draw,
        .step = tour,
        .max_fps = 60,
    };

    go(&fractal, 0);
    return sw_run(&app);
}
