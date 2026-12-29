/* A system monitor that is a swan.
 *
 * Each facet of the logo is a glass gauge, filled to its reading: the neck is
 * the CPU, the wing memory, the body the disk, the head its temperature, the
 * beak the network and the tail the battery. The lake shows the rest. CPU
 * load raises the waves, traffic falls as rain, heat reddens the moon, and
 * every core is a firefly that climbs as it works.
 *
 * The moon tells the time, if you look for long enough.
 *
 * The GPU draws the scene. Swan draws the words, buttons and graphs on top of
 * it, and a label that follows the facet you point at. Click to keep it. Drag
 * to turn. Click the water or press Space to scatter the swan. */
#define _POSIX_C_SOURCE 200809L
#include "swan-system.h"
#include "swan.h"
#include <glob.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* In the shader's order. */
enum { NETWORK, TEMPERATURE, CPU, MEMORY, DISK, BATTERY, FACETS };
enum { HISTORY = 60, MAX_CORES = 256, MAX_FLIES = 16, CARD = 64, STEPS = 30 };

/* What the shader needs: all of the 112 bytes there are. */
struct lake {
    float time;
    float yaw, pitch;     /* where the camera stands */
    float lamp_x, lamp_y; /* on screen, like f.at */
    float splash;         /* seconds since the facets scattered */
    float open[6];        /* each facet: 0 in place, 1 scattered */
    float level[6];       /* 0 to 1 */
    float wind, drift;    /* how high the waves are, and how far along */
    float heat, rain;     /* 0 to 1 */
    float hours;          /* for the moon: 0 to 12 */
    /* A bit for each facet that needs attention, then from bit 8 the
     * number of fireflies. */
    uint32_t alarms;
    uint32_t cores[4]; /* a byte for each firefly's load */
};

// clang-format off
SW_SHADER(gauges,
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

    // The bottom and top of each facet, for its liquid.
    static const float2 spans[6] = {
        float2(1.252, 1.608), float2(1.164, 1.592), float2(0.052, 1.296),
        float2(0.164, 1.064), float2(-0.034, 0.696), float2(-0.020, 0.558)
    };

    // As in readings[] below, or red for one that needs attention.
    float3 facetColor(SwanTheme theme, lake v, int i) {
        if (((v.alarms >> i) & 1) != 0) return theme.error;
        if (i < 3) return i == 0 ? theme.primary : i == 1 ? theme.warning : theme.secondary;
        return i == 3 ? theme.info : i == 4 ? theme.accent : theme.success;
    }

    // Mixing in OKLab is slow, so main does it once for every ray.
    struct Paint { float3 night, lamp; SwanTheme theme; };

    float3 turn(float3 v, float3 axis, float angle) {
        float c = cos(angle);
        return v * c + cross(axis, v) * sin(angle) + axis * dot(axis, v) * (1.0 - c);
    }

    float2 toward(float turned) {
        return float2(sin(6.2831853 * turned), cos(6.2831853 * turned));
    }

    // Shading for a crater: a rim that catches the sun, and a darker floor.
    float crater(float2 off, float wide, float2 sun) {
        off /= wide;
        float far = length(off);
        return -0.34 * dot(off, sun) * smoothstep(1.3, 0.8, far) - 0.12 * smoothstep(1.0, 0.6, far);
    }

    // The moon, from -1 to 1 across: its brightness, and in y how much of it
    // is glint. It tells the time to anyone who looks for long enough. The sun
    // goes round it once an hour, so the brightest edge is the minute. A young,
    // bright crater goes round in twelve, past twelve old ones near the rim.
    // The rest are there to keep the secret.
    float2 moonlight(float2 q, float hours) {
        float r = length(q);
        float2 sun = toward(frac(hours));
        float3 ball = float3(q, sqrt(max(1.0 - r * r, 0.0)));
        float light = 0.22 + 0.86 * smoothstep(-0.45, 1.0, dot(ball, normalize(float3(sun, 0.55))));

        // Dark seas, the same every night.
        float2 w = q + 0.16 * float2(sin(5.1 * q.y + 1.0), sin(4.3 * q.x + 2.0));
        float seas = smoothstep(0.42, 0.1, distance(w, float2(-0.3, 0.3))) + smoothstep(0.34, 0.08, distance(w, float2(0.2, 0.36))) + 0.8 * smoothstep(0.38, 0.1, distance(w, float2(-0.22, -0.22)));
        light *= 1.0 - 0.3 * saturate(seas);

        float near = round(12.0 * atan2(q.x, q.y) / 6.2831853);
        float n = near < 0.0 ? near + 12.0 : near;
        float odd = frac(sin(12.9 * n + 4.0) * 437.5);
        float other = frac(sin(7.7 * n + 1.0) * 291.3);
        float wide = (int(n) % 3 == 0 ? 0.07 : 0.03) + 0.03 * odd;
        float relief = crater(q - toward((near + 0.24 * (other - 0.5)) / 12.0) * (0.74 + 0.12 * odd), wide, sun);
        for (int i = 0; i < 7; i++) {
            float2 at = toward(0.381966 * i + 0.09) * (0.14 + 0.075 * i);
            relief += (0.5 + 0.06 * i) * crater(q - at, 0.022 + 0.016 * ((i * 3) % 5), sun);
        }
        light *= 1.0 + relief;

        // The young one, with rays of dust thrown out around it.
        float2 off = q - 0.47 * toward(hours / 12.0);
        float far = length(off);
        float a = atan2(off.y, off.x);
        float rays = 0.5 + 0.28 * sin(5.0 * a + 1.0) + 0.22 * sin(8.0 * a + 2.0);
        light += 0.42 * smoothstep(0.055, 0.02, far) + 0.34 * lerp(1.0, rays, smoothstep(0.03, 0.16, far)) * exp(-7.0 * far);

        float2 glint = q - 0.985 * sun;
        return float2(light, exp(-420.0 * dot(glint, glint)));
    }

    // The sky, with the moon over the swan's back wherever the camera goes. It
    // reddens with heat.
    float3 sky(Paint paint, lake v, float3 d) {
        float3 ahead = float3(-sin(v.yaw), 0, cos(v.yaw));
        float3 color = lerp(paint.night, paint.theme.primary, 0.25 * exp(-9.0 * abs(d.y)));
        float depth = dot(d, ahead);
        if (depth <= 0.0) return color;

        const float size = 0.094;
        float2 at = float2(dot(d, float3(ahead.z, 0, -ahead.x)), d.y) / depth - float2(-0.068, 0.106);
        float r = length(at);
        float3 moon = lerp(paint.theme.secondary, paint.theme.error, v.heat);
        color = lerp(color, moon, 0.14 * exp(-14.0 * max(r - size, 0.0)));
        if (r > 1.3 * size) return color;

        float2 light = moonlight(at / size, v.hours);
        float edge = smoothstep(size + 0.0012, size - 0.0012, r);
        color = lerp(color, moon, min((0.72 + 0.15 * v.heat) * light.x, 1.0) * edge);
        return lerp(color, paint.lamp, 0.45 * light.y);
    }

    // A ray and the lamp, as one facet sees them when it lies in its place.
    struct View { float3 o, d, lamp; };

    View enter(float open, int i, float side, float3 o, float3 d, float3 lamp) {
        // Near and far sides are the same facets with z flipped.
        float3 flip = float3(1, 1, side);
        View w = { o * flip, d * flip, lamp * flip };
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

    struct Hit { float t, cover, inside, side, open, level; float2 out; int facet; };

    float3 shade(Paint paint, lake v, Hit hit, float3 o, float3 d, float3 lamp) {
        View w = enter(hit.open, hit.facet, hit.side, o, d, lamp);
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

        // Liquid light fills the glass to the reading, and slops about.
        int i = hit.facet;
        float2 p = w.o.xy + hit.t * d.xy;
        float slop = (0.006 + 0.012 * v.wind) * (sin(11.0 * p.x + 2.0 * v.drift + i) + sin(17.0 * p.x - 1.3 * v.drift));
        float depth = hit.level + slop - p.y;
        float wet = smoothstep(-0.004, 0.004, depth);
        float3 color = facetColor(paint.theme, v, i);
        float pulse = ((v.alarms >> i) & 1) != 0 ? 0.8 + 0.2 * sin(5.0 * v.time) : 1.0;
        color = lerp(lerp(paint.night, color, 0.22), color * pulse * (0.9 + 0.25 * exp(-9.0 * max(depth, 0.0))), wet);
        color = lerp(color, paint.lamp, 0.55 * exp(-abs(depth) / 0.007));
        float3 c = color * (0.84 + 0.8 * lit * near + 0.14 * dot(m, float3(-0.3, 0.8, -0.5)));
        c += paint.lamp * near * (0.35 * shine + 0.3 * bevel * saturate(facing));
        return lerp(c, paint.lamp, 0.22 * rim + 0.05 * bevel);
    }

    // The facets and the lamp along a ray, over the colour behind them. pixel
    // is the width of a pixel one unit away.
    float3 trace(Paint paint, lake v, float3 o, float3 d, float pixel, float3 lamp, float furthest, float3 color) {
        Hit none = { 1e9, 0, 0, 0, 0, 0, float2(0.0), 0 };
        Hit first = none;
        Hit second = none;
        // Most rays pass well clear of the swan, even with its facets scattered.
        float3 centre = float3(0, 0.75, 0);
        float reach = 1.35 + 1.6 * max(max(max(v.open[0], v.open[1]), max(v.open[2], v.open[3])), max(v.open[4], v.open[5]));
        bool close = distance(centre, o + max(dot(centre - o, d), 0.0) * d) < reach;
        // Unrolled, because looking up v's arrays by a variable is slow.
        if (close) [ForceUnroll] for (int j = 0; j < 12; j++) {
            int i = j % 6;
            float side = j < 6 ? -1.0 : 1.0;
            View w = enter(v.open[i], i, side, o, d, lamp);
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

            Hit hit = { t, 0.94 * cover, -edge, side, v.open[i], lerp(spans[i].x, spans[i].y, v.level[i]), out, i };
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

        int flies = int(v.alarms >> 8);
        // A firefly for each core, along the far shore. Work lifts it.
        [ForceUnroll] for (int j = 0; j < 4; j++) for (int k = 0; k < 4; k++) {
            int i = 4 * j + k;
            if (i >= flies) break;
            float load = float((v.cores[j] >> (8 * k)) & 255) / 255.0;
            float3 fly = float3(lerp(-1.75, 1.75, (i + 0.5) / flies), 0.1 + 1.35 * load, 1.2);
            fly += 0.025 * float3(sin(1.1 * v.time + 2.0 * i), sin(1.7 * v.time + 3.0 * i), 0);
            t = dot(fly - o, d);
            if (t <= 0.0 || t > furthest) continue;
            float r = distance(fly, o + t * d);
            if (r > 0.3) continue;
            float glow = smoothstep(0.022, 0.012, r) + (0.25 + 0.5 * load) * exp(-22.0 * r) * smoothstep(0.3, 0.2, r);
            float hidden = t > first.t ? 1.0 - first.cover : 1.0;
            color = lerp(color, lerp(paint.lamp, paint.theme.error, smoothstep(0.6, 1.0, load)), saturate(glow) * hidden);
        }
        return color;
    }

    float chance(float2 p) {
        return frac(sin(dot(p, float2(127.1, 311.7))) * 43758.5453);
    }

    // The slope of the water: wind, rings from the hull, a splash, and rain.
    float2 waves(float2 p, lake v) {
        float2 slope = float2(0.0);
        for (int i = 0; i < 5; i++) {
            float angle = 1.1 + 1.9 * i;
            float2 way = float2(cos(angle), sin(angle));
            float k = 5.0 + 3.7 * i;
            slope += way * cos(k * dot(way, p) + (1.0 + 0.45 * i) * v.drift + 2.0 * i) * (0.008 + 0.05 * v.wind);
        }
        float2 hull = p * float2(0.8, 1.5);
        float r = max(length(hull), 0.01);
        slope += hull / r * cos(20.0 * r - 2.2 * v.time) * 0.05 * exp(-1.7 * r);
        float front = r - 1.3 * v.splash;
        slope += hull / r * cos(24.0 * front) * 0.3 * exp(-7.0 * front * front - 1.3 * v.splash);
        for (int i = 0; i < 2 && v.rain > 0.0; i++) {
            // One drop at a time in each square, somewhere new every time.
            float2 at = p / 0.42 + 0.5 * i;
            float2 square = floor(at);
            float clock = 0.9 * v.time + chance(square + 7.0 * i);
            float age = frac(clock);
            float2 roll = square + 31.0 * floor(clock) + 7.0 * i;
            float2 d = frac(at) - lerp(0.35, 0.65, float2(chance(roll), chance(roll + 5.0)));
            float ring = length(d);
            float x = 26.0 * (ring - 0.33 * age);
            float strength = step(chance(roll + 9.0), v.rain) * (1.0 - age) * exp(-0.35 * x * x);
            slope += d / max(ring, 0.01) * cos(x) * strength * 0.45;
        }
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
        float3 bob = float3(0, (0.01 + 0.025 * v.wind) * sin(1.3 * v.drift) - 0.01, 0);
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

struct reading {
    const char *name;
    sw_color color;
    float x, y, z, reach; /* the facet's middle, to point at */
};

static const struct reading readings[FACETS] = {
    [NETWORK] = { "Network", SW_PRIMARY, 0.73f, 1.44f, 0.06f, 0.3f },
    [TEMPERATURE] = { "Heat", SW_WARNING, 0.45f, 1.37f, 0.07f, 0.24f },
    [CPU] = { "CPU", SW_SECONDARY, 0.62f, 0.72f, 0.1f, 0.5f },
    [MEMORY] = { "Memory", SW_INFO, -0.19f, 0.7f, 0.34f, 0.5f },
    [DISK] = { "Disk", SW_ACCENT, 0.21f, 0.22f, 0.2f, 0.4f },
    [BATTERY] = { "Battery", SW_SUCCESS, -0.55f, 0.27f, 0.14f, 0.4f },
};

struct monitor {
    struct lake lake;

    /* The system, read once a second. */
    bool invented; /* for screenshots, which shouldn't show yours */
    uint32_t samples;
    struct swansys_cpu cpu, cores[MAX_CORES];
    struct swansys_network network;
    struct swansys_battery_info battery;
    char sensor[256], interface[32], host[64], uptime[32], clock[16];
    float level[FACETS]; /* where the liquid is heading */
    int flies;
    float load[MAX_FLIES], shown[MAX_FLIES]; /* likewise the fireflies */
    float history[FACETS][HISTORY];          /* 0 to 100 */
    char value[FACETS][24], detail[FACETS][64];

    /* The scene. */
    float speed[FACETS]; /* how fast each facet opens */
    float yaw, pitch;    /* where the camera is heading */
    float scattered;     /* seconds since the facets were let go */
    int hovered, pinned; /* facets, or -1 */
    int pointed;         /* what this frame has found under the pointer */
    bool pointing;
    float pointer_x, pointer_y;
};

/* Reading the system. */

static void set(struct monitor *m, int i, float level, bool alarm) {
    m->level[i] = fminf(1, fmaxf(0, level));
    if (alarm)
        m->lake.alarms |= 1u << i;
    else
        m->lake.alarms &= ~(1u << i);
}

/* The processor's own sensor, if the kernel names one we know. */
static void find_sensor(struct monitor *m) {
    glob_t files;
    if (glob("/sys/class/hwmon/hwmon*/name", 0, NULL, &files))
        return;
    for (size_t i = 0; i < files.gl_pathc && !m->sensor[0]; i++) {
        char name[32] = "";
        FILE *f = fopen(files.gl_pathv[i], "r");
        if (!f)
            continue;
        if (fscanf(f, "%31s", name) == 1 &&
            (!strcmp(name, "coretemp") || !strcmp(name, "k10temp") ||
             !strcmp(name, "zenpower") || !strcmp(name, "cpu_thermal")))
            snprintf(m->sensor, sizeof m->sensor, "%.*stemp1_input",
                     (int)(strlen(files.gl_pathv[i]) - 4), files.gl_pathv[i]);
        fclose(f);
    }
    globfree(&files);
}

/* The interface of the default route. */
static bool find_interface(char *name) {
    char line[256];
    unsigned long to;
    bool found = false;
    FILE *f = fopen("/proc/net/route", "r");
    if (!f)
        return false;
    while (!found && fgets(line, sizeof line, f))
        found = sscanf(line, "%31s %lx", name, &to) == 2 && !to;
    fclose(f);
    return found;
}

static void rate(char *text, size_t size, double bytes) {
    if (bytes < 1e6)
        snprintf(text, size, "%.0f KB/s", bytes / 1e3);
    else
        snprintf(text, size, "%.1f MB/s", bytes / 1e6);
}

static void read_cpu(struct monitor *m) {
    swansys_read_cpu(&m->cpu);
    size_t count = swansys_read_cores(m->cores, MAX_CORES);
    if (count > MAX_CORES)
        count = MAX_CORES;
    /* Past sixteen cores, neighbours share a firefly. */
    int flies = (int)(count < MAX_FLIES ? count : MAX_FLIES);
    float most = 0;
    for (int i = 0; i < flies; i++) {
        size_t from = i * count / flies, to = (i + 1) * count / flies;
        float sum = 0;
        for (size_t j = from; j < to; j++) {
            float busy = m->cores[j].ready ? m->cores[j].percent : 0;
            sum += busy;
            most = fmaxf(most, busy);
        }
        m->load[i] = sum / (float)(to - from) / 100;
    }
    m->flies = flies;

    float percent = m->cpu.ready ? m->cpu.percent : 0;
    set(m, CPU, percent / 100, percent > 90);
    snprintf(m->value[CPU], sizeof m->value[CPU], "%.0f%%", percent);
    snprintf(m->detail[CPU], sizeof m->detail[CPU],
             "%zu cores, the busiest at %.0f%%", count, most);
}

static void read_memory(struct monitor *m) {
    struct swansys_memory memory;
    if (!swansys_read_memory(&memory))
        return;
    const double gb = 1024 * 1024;
    set(m, MEMORY, memory.percent / 100, memory.percent > 90);
    snprintf(m->value[MEMORY], sizeof m->value[MEMORY], "%.0f%%",
             memory.percent);
    snprintf(m->detail[MEMORY], sizeof m->detail[MEMORY],
             "%.1f of %.1f GB, and %.1f GB of swap", memory.used_kib / gb,
             memory.total_kib / gb, memory.swap_used_kib / gb);
}

static void read_disk(struct monitor *m) {
    struct swansys_disk disk;
    if (!swansys_read_disk(&disk, "/"))
        return;
    set(m, DISK, disk.percent / 100, disk.percent > 90);
    snprintf(m->value[DISK], sizeof m->value[DISK], "%.0f%%", disk.percent);
    snprintf(m->detail[DISK], sizeof m->detail[DISK],
             "%.0f GB free of %.0f on /", disk.available_bytes / 1e9,
             disk.total_bytes / 1e9);
}

/* The head fills from 30 to 100 degrees. */
static void read_temperature(struct monitor *m) {
    float celsius;
    if (!m->sensor[0] || !swansys_read_temperature(&celsius, m->sensor)) {
        set(m, TEMPERATURE, 0, false);
        strcpy(m->value[TEMPERATURE], "-");
        strcpy(m->detail[TEMPERATURE], "No processor sensor found");
        return;
    }
    set(m, TEMPERATURE, (celsius - 30) / 70, celsius > 90);
    snprintf(m->value[TEMPERATURE], sizeof m->value[TEMPERATURE], "%.0f°C",
             celsius);
    strcpy(m->detail[TEMPERATURE], "The processor. It fills at 100°C");
}

/* Each step of ten in speed fills a fifth: 1 KB/s is empty, 100 MB/s full. */
static void read_network(struct monitor *m) {
    struct swansys_network *n = &m->network;
    double down = 0, up = 0;
    if (!find_interface(m->interface) ||
        !swansys_read_network(n, m->interface)) {
        set(m, NETWORK, 0, false);
        strcpy(m->value[NETWORK], "Offline");
        strcpy(m->detail[NETWORK], "No default route");
        return;
    }
    if (n->ready) {
        down = n->rx_bytes_per_second;
        up = n->tx_bytes_per_second;
    }
    char in[24], out[24];
    rate(in, sizeof in, down);
    rate(out, sizeof out, up);
    set(m, NETWORK, (float)log10(fmax(1, (down + up) / 1e3)) / 5, false);
    rate(m->value[NETWORK], sizeof m->value[NETWORK], down + up);
    snprintf(m->detail[NETWORK], sizeof m->detail[NETWORK], "%s down, %s up",
             in, out);
}

static void read_battery(struct monitor *m) {
    struct swansys_battery_info *b = &m->battery;
    if (!swansys_read_battery(b) || b->percent < 0) {
        /* On mains: a full tail. */
        set(m, BATTERY, 1, false);
        strcpy(m->value[BATTERY], "Mains");
        strcpy(m->detail[BATTERY], "No battery");
        return;
    }
    set(m, BATTERY, (float)b->percent / 100, b->percent < 15 && !b->charging);
    snprintf(m->value[BATTERY], sizeof m->value[BATTERY], "%d%%", b->percent);
    strcpy(m->detail[BATTERY], b->full       ? "Full"
                               : b->charging ? "Charging"
                                             : "Running on battery");
}

static void read_host(struct monitor *m) {
    struct swansys_host host;
    struct swansys_uptime up;
    if (swansys_read_host(&host))
        snprintf(m->host, sizeof m->host, "%.63s", host.hostname);
    if (swansys_read_uptime(&up))
        snprintf(m->uptime, sizeof m->uptime, "up %ldd %ldh %ldm",
                 up.seconds / 86400, up.seconds / 3600 % 24,
                 up.seconds / 60 % 60);
    time_t now = time(NULL);
    struct tm tm;
    localtime_r(&now, &tm);
    strftime(m->clock, sizeof m->clock, "%H:%M", &tm);
    m->lake.hours = (float)(tm.tm_hour % 12) + (float)tm.tm_min / 60 +
                    (float)tm.tm_sec / 3600;
}

/* A machine busy enough to look at. */
static void invent(struct monitor *m) {
    static const float level[] = { 0.62f, 0.44f, 0.38f, 0.71f, 0.56f, 0.83f };
    static const char *const value[] = { "1.3 MB/s", "61°C", "38%",
                                         "71%",      "56%",  "83%" };
    float t = (float)m->samples;
    for (int i = 0; i < FACETS; i++) {
        set(m, i, level[i], false);
        strcpy(m->value[i], value[i]);
        for (int j = 0; j < HISTORY; j++) {
            float x = (float)j + t;
            m->history[i][j] =
                100 * level[i] *
                (1 + 0.3f * sinf(0.21f * x + (float)i) * sinf(0.083f * x));
        }
    }
    m->flies = 8;
    for (int i = 0; i < 8; i++)
        m->load[i] = 0.4f + 0.35f * sinf(2.4f * (float)i);
    strcpy(m->host, "lake");
    strcpy(m->uptime, "up 3d 4h 12m");
    strcpy(m->clock, "22:10");
    m->lake.hours = 10 + 10 / 60.0f;
}

static bool sample(sw_io *io, void *data) {
    (void)io;
    struct monitor *m = data;
    m->samples++;
    if (m->invented) {
        invent(m);
        return true;
    }
    read_cpu(m);
    read_memory(m);
    read_disk(m);
    read_temperature(m);
    read_network(m);
    read_battery(m);
    read_host(m);
    for (int i = 0; i < FACETS; i++) {
        memmove(m->history[i], m->history[i] + 1,
                sizeof m->history[i] - sizeof *m->history[i]);
        m->history[i][HISTORY - 1] = 100 * m->level[i];
    }
    return true;
}

/* The scene. */

static float ease(float from, float to, float speed, float dt) {
    return from + (to - from) * (1 - expf(-speed * dt));
}

static void scatter(struct monitor *m) {
    m->scattered = 0;
    m->lake.splash = 0;
}

static int focus(const struct monitor *m) {
    return m->hovered >= 0 ? m->hovered : m->pinned;
}

static bool step(void *data) {
    struct monitor *m = data;
    struct lake *l = &m->lake;
    const float dt = 1.0f / STEPS;

    l->time = fmodf(l->time + dt, 3600);
    l->splash += dt;
    m->scattered += dt;
    for (int i = 0; i < FACETS; i++) {
        l->level[i] = ease(l->level[i], m->level[i], 3, dt);
        /* Fold from the tail forward. The chosen facet floats out. */
        float fold = 1.2f + 0.13f * (float)(FACETS - 1 - i);
        float target = m->scattered < fold ? 1 : i == focus(m) ? 0.13f : 0;
        /* Springs, in steps small enough to stay stable. */
        for (int part = 0; part < 4; part++) {
            m->speed[i] +=
                dt / 4 * (45 * (target - l->open[i]) - 9 * m->speed[i]);
            l->open[i] += dt / 4 * m->speed[i];
        }
    }
    l->alarms = (l->alarms & 0xff) | (uint32_t)m->flies << 8;
    memset(l->cores, 0, sizeof l->cores);
    for (int i = 0; i < m->flies; i++) {
        m->shown[i] = ease(m->shown[i], m->load[i], 2.5f, dt);
        l->cores[i / 4] |= (uint32_t)(255 * m->shown[i] + 0.5f)
                           << (8 * (i % 4));
    }

    l->wind = ease(l->wind, m->level[CPU], 1, dt);
    l->drift = fmodf(l->drift + dt * (0.7f + 2 * l->wind), 3600);
    l->rain = ease(l->rain, m->level[NETWORK], 1, dt);
    l->heat =
        ease(l->heat, fmaxf(0, m->level[TEMPERATURE] - 0.4f) / 0.6f, 1, dt);

    /* Left alone, the camera sways and the lamp wanders. */
    float t = l->time;
    l->yaw = ease(l->yaw, m->yaw + 0.22f * sinf(0.3f * t), 7, dt);
    l->pitch = ease(l->pitch, m->pitch, 7, dt);
    float x = m->pointing ? m->pointer_x : 1.1f * sinf(0.35f * t + 0.6f);
    float y = m->pointing ? m->pointer_y : -0.45f + 0.2f * sinf(0.6f * t);
    l->lamp_x = ease(l->lamp_x, x, 9, dt);
    l->lamp_y = ease(l->lamp_y, y, 9, dt);
    return true;
}

/* Where the middle of a facet is on screen, like f.at, by the same camera as
 * the shader. Returns how much one of the swan's units covers there. */
static float project(const struct lake *l, int i, float aspect, float *x,
                     float *y) {
    const struct reading *r = &readings[i];
    float sy = sinf(l->yaw), cy = cosf(l->yaw);
    float sp = sinf(l->pitch), cp = cosf(l->pitch);
    float open = l->open[i];
    float px = r->x * (1 + 0.8f * open);
    float py = r->y - 0.5f + (0.8f * r->y - 0.11f) * open;
    float pz = r->z + (0.45f + 0.12f * (float)i) * open;
    /* The side that faces the camera. */
    if (cy > 0)
        pz = -pz;
    float back = pz * cy - px * sy;
    float scale = 3.7f * fminf(1, aspect / 1.15f) / (5 + back * cp - py * sp);
    *x = scale * (px * cy + pz * sy);
    *y = -scale * (py * cp + back * sp);
    return scale;
}

static int facet_at(const struct lake *l, float x, float y, float aspect) {
    float best = 1;
    int found = -1;
    for (int i = 0; i < FACETS; i++) {
        float at_x, at_y;
        float scale = project(l, i, aspect, &at_x, &at_y);
        float d = hypotf(x - at_x, y - at_y) / scale / readings[i].reach;
        if (d < best) {
            best = d;
            found = i;
        }
    }
    return found;
}

static void steer(struct monitor *m, const sw_pointer *p) {
    m->pointing = p->h > 0 && (p->over || p->down);
    if (!m->pointing)
        return;
    m->pointer_x = (2 * p->x - p->w) / p->h;
    m->pointer_y = (2 * p->y - p->h) / p->h;
    m->yaw -= 3 * p->dx / p->h;
    m->pitch += 1.5f * p->dy / p->h;
    m->pitch = fminf(1.2f, fmaxf(0.04f, m->pitch));
    /* Facets in flight aren't where they seem to be. */
    if (m->scattered > 2.5f)
        m->pointed =
            facet_at(&m->lake, m->pointer_x, m->pointer_y, p->w / p->h);
    if (p->clicked && m->pointed < 0)
        scatter(m);
    else if (p->clicked)
        m->pinned = m->pinned == m->pointed ? -1 : m->pointed;
}

/* The lake in words, and what is wrong, if anything. */
static void forecast(const struct monitor *m, char *title, char *text,
                     size_t size) {
    float cpu = m->level[CPU], net = m->level[NETWORK];
    snprintf(title, size, "%s%s",
             cpu < 0.15f   ? "Calm"
             : cpu < 0.4f  ? "Light breeze"
             : cpu < 0.75f ? "Choppy"
                           : "Storm",
             net > 0.6f   ? ", heavy rain"
             : net > 0.3f ? ", showers"
                          : "");
    const char *trouble = NULL;
    for (int i = 0; i < FACETS; i++)
        if (m->lake.alarms >> i & 1)
            trouble = readings[i].name;
    text[0] = 0;
    if (trouble)
        snprintf(text, size, "%s needs attention", trouble);
}

/* A theme colour that lets the lake through. */
static uint32_t tint(sw_ui *ui, sw_color color, unsigned alpha) {
    return (sw_argb(ui, color) & 0xffffff) | alpha << 24;
}

/* Swan's own drawing, following a facet that the GPU draws. Positions are
 * from the bottom left of the scene. */
static void callout(sw_ui *ui, const struct monitor *m, int i, int width,
                    int height) {
    char title[64];
    float x, y;
    project(&m->lake, i, (float)width / (float)height, &x, &y);
    int px = (int)lroundf((x * (float)height + (float)width) / 2);
    int py = (int)lroundf((y - 1) * (float)height / 2);

    snprintf(title, sizeof title, "%s  %s", readings[i].name, m->value[i]);
    int line = sw_text_height(ui) + 4;
    int a = sw_text_width(ui, title);
    int b = sw_text_width(ui, m->detail[i]);
    int w = (a > b ? a : b) + 24, h = 2 * line + 12;
    /* To the side with more room, inside the scene. */
    int left = px < width / 2 ? px - w - 28 : px + 28;
    left = left > width - w - 8 ? width - w - 8 : left;
    left = left < 8 ? 8 : left;
    int top = py - h / 2;
    uint32_t ink = sw_argb(ui, SW_BASE_CONTENT);

    /* A line from the facet to the words. */
    int from = left > px ? px : left + w, to = left > px ? left : px;
    if (to > from)
        sw_fill_argb(ui, (sw_rect){ from, py, to - from, 1 }, 0, ink);
    sw_fill_argb(ui, (sw_rect){ px - 3, py - 3, 7, 7 }, 3, ink);
    sw_fill_argb(ui, (sw_rect){ left, top, w, h }, 8,
                 tint(ui, SW_BASE_100, 215));
    sw_text(ui, left + 12, top + 8, title, sw_c.base_content);
    sw_text(ui, left + 12, top + 8 + line, m->detail[i], sw_c.muted);
}

static void card(sw_ui *ui, struct monitor *m, int i) {
    bool alarm = m->lake.alarms >> i & 1;
    bool chosen = focus(m) == i;
    /* A pane of glass, brighter when chosen. */
    sw_div(ui, sw_s.flex_1, sw_s.h_px(CARD), sw_s.p(2), sw_s.gap(1),
           sw_s.bg.base_100, sw_s.bg_opacity(chosen ? 82 : 47), sw_s.rounded.lg,
           sw_s.cache(m->samples * 4 + chosen * 2 + alarm)) {
        sw_div(ui, sw_s.flex_row) {
            sw_label(ui, readings[i].name, sw_s.text.xs);
            sw_spacer(ui);
            sw_label(ui, m->value[i], sw_s.text.xs, sw_s.font.bold,
                     sw_s.whitespace_nowrap);
        }
        sw_pointer p;
        swc_graph(ui, m->history[i], HISTORY, sw_s.w_full, sw_s.h(7),
                  sw_s.bg_color(alarm ? SW_ERROR : readings[i].color),
                  sw_s.pointer(&p));
        if (p.over)
            m->pointed = i;
        if (p.clicked)
            m->pinned = m->pinned == i ? -1 : i;
    }
}

/* Ordinary widgets, laid out over the lake. */
static void widgets(sw_ui *ui, struct monitor *m) {
    char title[64], text[64];

    sw_div(ui, sw_s.flex_row, sw_s.items.center) {
        sw_label(ui, m->host, sw_s.font.bold);
        sw_label(ui, m->uptime, sw_s.text.muted);
        sw_spacer(ui);
        sw_label(ui, m->clock);
        if (sw_btn(ui, "Scatter", sw_s.sm))
            scatter(m);
        if (sw_btn(ui, sw_theme_name(ui), sw_s.sm, sw_s.outline))
            sw_next_theme(ui);
    }
    sw_spacer(ui);
    forecast(m, title, text, sizeof title);
    sw_div(ui, sw_s.gap(1)) {
        sw_label(ui, title);
        if (text[0])
            sw_label(ui, text, sw_s.text.error);
    }
    sw_div(ui, sw_s.flex_row) {
        static const int order[] = { CPU,         MEMORY,  DISK,
                                     TEMPERATURE, NETWORK, BATTERY };
        for (int i = 0; i < FACETS; i++)
            sw_key(ui, order[i])
                card(ui, m, order[i]);
    }
}

static void draw(sw_ui *ui, void *data) {
    struct monitor *m = data;
    sw_rect window = sw_window_rect(ui);
    int width = window.w - 16, height = window.h - 16;

    m->pointed = -1;
    sw_div(ui, sw_s.flex_1, sw_s.gap(0)) {
        sw_pointer p;
        sw_shader(ui, gauges, &m->lake, sw_s.grow(1), sw_s.pointer(&p));
        steer(m, &p);
        if (sw_shortcut(ui, "space"))
            scatter(m);
        if (sw_shortcut(ui, "escape"))
            m->pinned = -1;
        sw_space(ui, 0, 0);
        if (focus(m) >= 0 && height > 0 && m->scattered > 2.5f)
            callout(ui, m, focus(m), width, height);
        sw_div(ui, sw_s.absolute, sw_s.inset(0), sw_s.p(3)) {
            widgets(ui, m);
        }
    }
    m->hovered = m->pointed;
}

static void start(sw_io *io, void *data) {
    (void)data;
    sw_every(io, 1000, sample);
}

int main(void) {
    static struct monitor monitor = {
        .lake = { .pitch = 0.06f, .splash = 60, .lamp_y = -0.4f },
        .pitch = 0.06f,
        .scattered = 60,
        .hovered = -1,
        .pinned = -1,
    };
    monitor.invented = getenv("SWAN_SHOT") != NULL;
    find_sensor(&monitor);
    sw_app app = {
        .name = "swan-monitor",
        .width = 900,
        .height = 760,
        .theme = "nord",
        .state = &monitor,
        .draw = draw,
        .start = start,
        .step = step,
        .steps_per_second = STEPS, /* a monitor shouldn't be the load */
    };
    return sw_run(&app);
}
