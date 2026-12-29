/* Nebula: a process monitor drawn on the GPU.
 *
 * Every process is a glowing orb. It grows with its memory, or with its
 * CPU if you switch the field to CPU; either way it pulses and burns hotter
 * with CPU. Memory is PSS by default: shared pages are split between the
 * processes that share them, so a program that maps a large library isn't
 * charged for all of it. Where PSS can't be read (other users' processes),
 * RSS stands in. Orbs pack themselves with a little physics, and
 * processes with the same name drift together into clusters. New processes
 * fly in, and ones that exit fade away. Under the field, a ribbon shows each
 * CPU core over the last minute.
 *
 * Both are shaders (SW_SHADER): the field draws every orb as an antialiased,
 * lit sphere with a glow, and the ribbon is a heatmap that scrolls smoothly
 * between samples.
 * Everything around them is ordinary swan: a filter box, the selected
 * process with its CPU history, the top processes, and totals.
 *
 * Field: hover to inspect, click to select, drag to pan, scroll to zoom.
 * Keys, unless you are typing in the filter: arrows step through processes by
 * size, WASD pans,
 * + and - zoom, F fits everything, M cycles sizing (PSS, RSS, CPU), C
 * switches colours (by name or by CPU heat), space pauses sampling and
 * Escape deselects.
 *
 * tick reads /proc, step runs the physics 30 times a second, and draw only
 * shows state. The shaders take their own time from f.time. Screenshots use
 * invented processes. */
#define _POSIX_C_SOURCE 200809L
#include "swan-system.h"
#include "swan.h"
#include <ctype.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    MAX_ORBS = 1024,
    MAX_CORES = 64,
    RIBBON = 120, /* core samples kept, two a second: a minute */
    HISTORY = 60, /* selected process CPU, one a second */
    TOP = 7,
    PSS_INTERVAL = 10, /* samples between PSS reads of each process */
};

/* What orbs are sized by. */
enum measure { BY_PSS, BY_RSS, BY_CPU };

struct orb {
    int pid;
    char name[64];
    unsigned group;     /* hash of name */
    float x, y, vx, vy; /* world units, y down */
    float r, target_r;
    float cpu, target_cpu; /* percent of one CPU */
    unsigned long long rss_kib;
    unsigned long pss_kib;
    bool has_pss;
    unsigned long long size_kib; /* the memory the field shows */
    float alpha;
    bool alive;
    unsigned char history[HISTORY]; /* CPU, in percent */
};

struct nebula {
    struct swansys_processes table;
    struct orb orbs[MAX_ORBS];
    int count;
    int ticks;        /* two a second */
    unsigned samples; /* counts process samples, for sw_s.cache */
    bool paused, sampled;
    bool invented; /* for screenshots */

    /* Totals. */
    struct swansys_cpu cpu, cores[MAX_CORES];
    int core_count;
    unsigned char ribbon[MAX_CORES][RIBBON];
    bool new_cores; /* sampled since the last draw */
    float cores_at; /* sw_time of the last core sample */
    float cpu_percent;
    struct swansys_memory memory;
    struct swansys_uptime uptime;
    struct swansys_host host;

    /* Selection. */
    int selected, hovered; /* PIDs, 0 for none */

    /* Camera: the view eases towards the target. */
    float cx, cy, zoom, tx, ty, tzoom;
    bool follow; /* keep everything in view */
    float field_w, field_h;
    float travel; /* how far the pointer moved while pressed */

    /* From the field's keys, for tick. */
    int pan_x, pan_y, zooming;

    char query[64];
    bool heat_colors;
    enum measure measure;
    unsigned pss_phase;
};

/* Data. */

static unsigned hash(const char *s) {
    unsigned h = 2166136261u;
    while (*s)
        h = (h ^ (unsigned char)*s++) * 16777619u;
    return h;
}

/* PSS where it could be read, otherwise RSS. */
static unsigned long long memory_of(const struct nebula *n,
                                    const struct orb *o) {
    return n->measure == BY_RSS || !o->has_pss ? o->rss_kib : o->pss_kib;
}

static float radius_for(const struct nebula *n, const struct orb *o) {
    /* By CPU: a busy core is about the size of a 1 GiB process, and idle
     * processes are small beads. */
    if (n->measure == BY_CPU)
        return 1 + sqrtf(fmaxf(0, o->target_cpu)) * 1.8f;
    /* By memory, a little gentler than area for area, so one browser
     * doesn't swallow the field. Kernel threads are dust. */
    float kib = (float)o->size_kib;
    return kib > 0 ? 0.6f + powf(kib, 0.4f) / 12 : 0.35f;
}

static void resize(const struct nebula *n, struct orb *o) {
    o->size_kib = memory_of(n, o);
    o->target_r = radius_for(n, o);
}

/* Switch what orbs are sized by. They grow and shrink into their new
 * sizes, the physics repacks them, and the view refits. */
static void size_by(struct nebula *n, enum measure measure) {
    n->measure = measure;
    for (int i = 0; i < n->count; i++)
        resize(n, &n->orbs[i]);
    n->follow = true;
}

static struct orb *find(struct nebula *n, int pid) {
    for (int i = 0; i < n->count; i++)
        if (n->orbs[i].pid == pid)
            return &n->orbs[i];
    return NULL;
}

static bool matches(const struct nebula *n, const struct orb *o) {
    if (!n->query[0])
        return true;
    char pid[16];
    snprintf(pid, sizeof pid, "%d", o->pid);
    if (strncmp(pid, n->query, strlen(n->query)) == 0)
        return true;
    for (const char *s = o->name; *s; s++) {
        const char *a = s, *b = n->query;
        while (*a && *b &&
               tolower((unsigned char)*a) == tolower((unsigned char)*b))
            a++, b++;
        if (!*b)
            return true;
    }
    return false;
}

/* The centre of mass, and how far from it everything reaches. */
static float extent(const struct nebula *n, float *x, float *y) {
    float mass = 0, mx = 0, my = 0, most = 10;
    for (int i = 0; i < n->count; i++) {
        const struct orb *o = &n->orbs[i];
        float m = o->alive ? o->r * o->r : 0;
        mass += m;
        mx += o->x * m;
        my += o->y * m;
    }
    mx = mass > 0 ? mx / mass : 0;
    my = mass > 0 ? my / mass : 0;
    for (int i = 0; i < n->count; i++) {
        const struct orb *o = &n->orbs[i];
        if (o->alive)
            most = fmaxf(most, hypotf(o->x - mx, o->y - my) + o->r);
    }
    if (x)
        *x = mx;
    if (y)
        *y = my;
    return most;
}

/* A machine worth looking at, without showing anybody's processes. */
static void invent(struct nebula *n) {
    static const struct {
        const char *name;
        int count, mib;
        float cpu;
    } kinds[] = {
        { "firefox", 1, 940, 34 },    { "Web Content", 14, 170, 5 },
        { "code", 9, 240, 9 },        { "clangd", 1, 780, 88 },
        { "swan-monitor", 1, 38, 6 }, { "sway", 1, 120, 12 },
        { "postgres", 9, 46, 1 },     { "python3", 4, 130, 22 },
        { "zsh", 8, 9, 0 },           { "pipewire", 3, 18, 3 },
        { "systemd", 6, 14, 0 },      { "kworker", 60, 0, 0 },
        { "node", 3, 210, 15 },       { "foot", 5, 34, 1 },
    };
    static struct swansys_process items[160];
    size_t count = 0;
    for (size_t k = 0; k < sizeof kinds / sizeof *kinds; k++) {
        for (int i = 0; i < kinds[k].count; i++) {
            float vary = 0.6f + 0.4f * sinf((float)(7 * i + 1));
            struct swansys_process *p = &items[count++];
            *p = (struct swansys_process){ .has_pss = true };
            snprintf(p->pid, sizeof p->pid, "%zu", 400 + 13 * count);
            snprintf(p->name, sizeof p->name, "%s", kinds[k].name);
            p->cpu = kinds[k].cpu * vary;
            p->pss_kib = (unsigned long)((float)kinds[k].mib * 1024 * vary);
            p->rss_kib = p->pss_kib * 3 / 2;
        }
    }
    n->table.items = items;
    n->table.count = count;
    n->memory = (struct swansys_memory){ .percent = 41 };
    n->memory.total_kib = 16 << 20;
    n->memory.used_kib = n->memory.total_kib * 41 / 100;
    n->uptime = (struct swansys_uptime){ .seconds = 274320,
                                         .load = { 1.9f, 1.4f, 1.1f } };
    n->cpu_percent = 27;
    strcpy(n->host.hostname, "my-laptop");
    strcpy(n->host.kernel, "");
}

static void invent_cores(struct nebula *n) {
    n->core_count = 8;
    for (int c = 0; c < n->core_count; c++)
        for (int i = 0; i < RIBBON; i++) {
            float t = (float)(i + n->ticks);
            float wave = sinf(0.13f * t + (float)c * 1.7f) *
                         sinf(0.047f * t + (float)(c * c));
            n->ribbon[c][i] = (unsigned char)(255 * wave * wave);
        }
    n->new_cores = true;
}

static void sample_processes(struct nebula *n) {
    if (n->invented)
        invent(n);
    else
        swansys_read_processes(&n->table);
    for (int i = 0; i < n->count; i++)
        n->orbs[i].alive = false;
    float edge = extent(n, NULL, NULL) + 8;
    for (size_t i = 0; i < n->table.count; i++) {
        const struct swansys_process *p = &n->table.items[i];
        int pid = atoi(p->pid);
        struct orb *o = find(n, pid);
        if (!o && n->count < MAX_ORBS) {
            o = &n->orbs[n->count++];
            *o = (struct orb){ .pid = pid };
            snprintf(o->name, sizeof o->name, "%s", p->name);
            o->group = hash(o->name);
            /* The first sample spirals out from the middle; later
             * arrivals fly in from the edge. */
            float angle = (float)n->count * 2.39996f;
            float from = n->sampled ? edge : sqrtf((float)n->count) * 3;
            o->x = cosf(angle) * from;
            o->y = sinf(angle) * from;
        }
        if (!o)
            continue;
        /* PSS walks the process's page tables, so it is slow: read
         * each process once in PSS_INTERVAL samples, staggered by
         * PID, but new and selected processes straight away. The
         * table keeps readings from one sample to the next. */
        struct swansys_process *row = &n->table.items[i];
        if (!n->invented && n->measure != BY_RSS &&
            (row->pss_age == UINT_MAX || pid == n->selected ||
             (unsigned)pid % PSS_INTERVAL == n->pss_phase))
            swansys_read_pss(row);
        o->alive = true;
        o->rss_kib = p->rss_kib;
        o->pss_kib = row->pss_kib;
        o->has_pss = row->has_pss;
        o->target_cpu = p->cpu > 0 ? (float)p->cpu : 0;
        resize(n, o);
        if (!n->sampled)
            o->r = o->target_r;
        for (int j = 0; n->invented && !n->sampled && j < HISTORY; j++)
            o->history[j] = (unsigned char)fminf(
                100, o->target_cpu * (1 + 0.6f * sinf((float)j / 5) *
                                              sinf((float)(j + pid) / 13)));
    }
    n->pss_phase = (n->pss_phase + 1) % PSS_INTERVAL;
    n->sampled = true;
    n->samples++;

    for (int i = 0; i < n->count; i++) {
        struct orb *o = &n->orbs[i];
        memmove(o->history, o->history + 1, HISTORY - 1);
        o->history[HISTORY - 1] =
            o->alive ? (unsigned char)fminf(100, o->target_cpu) : 0;
    }

    if (n->invented)
        return;
    if (swansys_read_cpu(&n->cpu) && n->cpu.ready)
        n->cpu_percent = n->cpu.percent;
    swansys_read_memory(&n->memory);
    swansys_read_uptime(&n->uptime);
}

static void sample_cores(struct nebula *n) {
    if (n->invented) {
        invent_cores(n);
        return;
    }
    size_t count = swansys_read_cores(n->cores, MAX_CORES);
    n->core_count = count > MAX_CORES ? MAX_CORES : (int)count;
    for (int c = 0; c < n->core_count; c++) {
        memmove(n->ribbon[c], n->ribbon[c] + 1, RIBBON - 1);
        float percent = n->cores[c].ready ? n->cores[c].percent : 0;
        n->ribbon[c][RIBBON - 1] =
            (unsigned char)(fminf(100, fmaxf(0, percent)) * 2.55f);
    }
    n->new_cores = true;
}

/* Physics: pull towards the middle and towards your own kind, never
 * overlap. Positions are corrected directly, which keeps it stable. */
static void push(struct nebula *n) {
    for (int i = 0; i < n->count; i++) {
        struct orb *o = &n->orbs[i];
        o->r += ((o->alive ? o->target_r : 0) - o->r) * 0.04f;
        o->cpu += (o->target_cpu - o->cpu) * 0.03f;
        o->alpha = fminf(1, fmaxf(0, o->alpha + (o->alive ? 0.015f : -0.012f)));
        /* Gravity: springy far out, plus a small steady pull so tiny
         * orbs fall in too. */
        float d = hypotf(o->x, o->y), g = 0.0008f + (d > 2 ? 0.02f / d : 0);
        o->vx -= o->x * g;
        o->vy -= o->y * g;
    }
    for (int i = 0; i < n->count; i++) {
        struct orb *a = &n->orbs[i];
        for (int j = i + 1; j < n->count; j++) {
            struct orb *b = &n->orbs[j];
            float dx = b->x - a->x, dy = b->y - a->y;
            float d2 = dx * dx + dy * dy + 1e-4f;
            float gap = a->r + b->r + 0.4f;
            if (a->group == b->group && d2 < gap * gap * 36) {
                /* Same name: a gentle pull together. */
                float pull = 0.0002f;
                a->vx += dx * pull;
                a->vy += dy * pull;
                b->vx -= dx * pull;
                b->vy -= dy * pull;
            }
            if (d2 >= gap * gap)
                continue;
            float d = sqrtf(d2), push = (gap - d) / d * 0.5f;
            float wa = b->r * b->r / (a->r * a->r + b->r * b->r + 1e-4f);
            a->x -= dx * push * wa;
            a->y -= dy * push * wa;
            b->x += dx * push * (1 - wa);
            b->y += dy * push * (1 - wa);
        }
    }
    int kept = 0;
    for (int i = 0; i < n->count; i++) {
        struct orb *o = &n->orbs[i];
        o->x += o->vx;
        o->y += o->vy;
        o->vx *= 0.6f;
        o->vy *= 0.6f;
        if (!o->alive && o->alpha <= 0.01f)
            continue;
        if (kept != i)
            n->orbs[kept] = *o;
        kept++;
    }
    n->count = kept;
}

static void ease_camera(struct nebula *n) {
    if (n->follow && n->field_h > 0) {
        float reach = extent(n, &n->tx, &n->ty);
        /* Refit only when it's off by more than a tenth, so the view
         * doesn't breathe with every process that comes and goes. */
        float fit = fminf(n->field_w, n->field_h) / 2 / (reach * 1.05f);
        if (fabsf(fit / n->tzoom - 1) > 0.1f)
            n->tzoom = fit;
    }
    n->tx += (float)n->pan_x * 12 / n->zoom;
    n->ty += (float)n->pan_y * 12 / n->zoom;
    n->tzoom *= powf(1.04f, (float)n->zooming);
    if (n->pan_x || n->pan_y || n->zooming)
        n->follow = false;
    n->cx += (n->tx - n->cx) * 0.06f;
    n->cy += (n->ty - n->cy) * 0.06f;
    n->zoom *= powf(n->tzoom / n->zoom, 0.06f);
}

static bool tick(sw_io *io, void *data) {
    (void)io;
    struct nebula *n = data;

    if (n->paused)
        return false;
    if (n->ticks % 2 == 0) {
        bool first = !n->sampled;
        sample_processes(n);
        /* Settle the first layout before showing it, so the field
         * opens calm rather than collapsing into place. */
        for (int i = 0; first && i < 600; i++)
            push(n);
    }
    sample_cores(n);
    n->ticks++;
    return true;
}

/* Whether anything is still on its way, by enough to see. */
static bool moving(const struct nebula *n, const struct orb *before) {
    float unit = 0.02f / n->zoom; /* a fiftieth of a pixel */
    for (int i = 0; i < n->count; i++) {
        const struct orb *o = &n->orbs[i], *b = &before[i];
        if (o->pid != b->pid || fabsf(o->x - b->x) > unit ||
            fabsf(o->y - b->y) > unit || fabsf(o->r - b->r) > unit ||
            fabsf(o->cpu - b->cpu) > 0.01f || o->alpha != b->alpha)
            return true;
    }
    return n->pan_x || n->pan_y || n->zooming || fabsf(n->tx - n->cx) > unit ||
           fabsf(n->ty - n->cy) > unit ||
           fabsf(n->tzoom / n->zoom - 1) > 0.0005f;
}

static bool step(void *data) {
    struct nebula *n = data;
    static struct orb before[MAX_ORBS];
    int count = n->count;

    memcpy(before, n->orbs, (size_t)count * sizeof *before);
    push(n);
    ease_camera(n);
    return count != n->count || moving(n, before);
}

/* The field. */

/* What the shader is told, once a frame. Orbs are in order of size, so that
 * big ones cover the halos of small ones. Each pixel only looks at those that
 * reach its tile, a 24th by a 16th of the field: those of tile t are items from
 * first[t] up to first[t + 1]. */
struct field {
    float cx, cy, zoom;
    float height;          /* logical pixels, as zoom is for */
    int selected, hovered; /* orbs, or -1 */
    int by_heat;
    float x[1024], y[1024], r[1024], heat[1024], alpha[1024];
    int group[1024]; /* 0 to 255, from the name */
    int seed[1024];  /* each has a pattern of its own */
    int first[385];
    int items[8600];
};
enum {
    COLUMNS = 24,
    ROWS = 16,
    TILES = COLUMNS * ROWS,
    MAX_ITEMS = sizeof((struct field *)0)->items / sizeof(int),
};
_Static_assert(MAX_ORBS == sizeof((struct field *)0)->x / sizeof(float) &&
                   TILES + 1 == sizeof((struct field *)0)->first / sizeof(int),
               "as the struct says, which shaders need written as numbers");

/* clang-format off: this is Slang. */
SW_SHADER(
    orbs,
    float hash(float2 p) {
        float3 q = frac(float3(p.xyx) * 0.1031);
        q += dot(q, q.yzx + 33.33);
        return frac((q.x + q.y) * q.z);
    }

    float noise(float2 p) {
        float2 i = floor(p), f = p - i;
        f = f * f * (3.0 - 2.0 * f);
        return lerp(lerp(hash(i), hash(i + float2(1, 0)), f.x),
                    lerp(hash(i + float2(0, 1)), hash(i + 1.0), f.x), f.y);
    }

    float clouds(float2 p) {
        return 0.5 * noise(p) + 0.3 * noise(p * 2.1 + 9.0) +
               0.2 * noise(p * 4.3 + 31.0);
    }

    float marble(float3 p) {
        float3 i = floor(p), f = p - i;
        f = f * f * (3.0 - 2.0 * f);
        float2 a = i.xy + 37.0 * i.z, b = a + 37.0;
        float2 e = float2(1, 0);
        float near = lerp(lerp(hash(a), hash(a + e), f.x),
                          lerp(hash(a + e.yx), hash(a + e.xx), f.x), f.y);
        float back = lerp(lerp(hash(b), hash(b + e), f.x),
                          lerp(hash(b + e.yx), hash(b + e.xx), f.x), f.y);
        return lerp(near, back, f.z);
    }

    /* A ball of polished stone. Only its lightness is shaded, so it keeps
     * its hue. normal is towards the viewer, with y down. */
    float3 stone(float3 own, float3 next, float3 normal, float heat, float seed,
                 float time, float detail) {
        // Bands that swirl, tilted, on a ball that turns.
        float turn = seed + time * (0.05 + 0.25 * heat);
        float2 tilted = float2(normal.x * 0.94 + normal.y * 0.34,
                               normal.y * 0.94 - normal.x * 0.34);
        float3 q = float3(tilted.x * cos(turn) + normal.z * sin(turn), tilted.y,
                          normal.z * cos(turn) - tilted.x * sin(turn));
        float swirl = marble(q * 2.3 + seed);
        float band = 0.5 + 0.5 * sin(q.y * 7.0 + 7.0 * swirl + seed);
        float3 color = lerp(own, next, 0.45 * detail * band * swirl);
        color.x += detail * (0.13 * band - 0.07);

        float light = dot(normal, normalize(float3(-0.5, -0.6, 0.7)));
        float lit = smoothstep(-0.35, 1.0, light);
        color.x += 0.46 * lit - 0.38;
        color.yz *= 0.85 + 0.3 * lit;

        // Busy ones are molten between the bands.
        float melt =
            heat * (0.35 + 0.65 * detail * (1.0 - band)) * normal.z * normal.z;
        color = lerp(color, float3(0.95, own.yz * 0.7), 0.6 * melt);

        // Polish: a thin film at the rim, a bright sky above and a
        // low light behind it, and the lamp.
        float rim = 1.0 - normal.z;
        rim *= rim * rim;
        color = lerp(color, float3(max(own.x, next.x) + 0.1, next.yz * 1.2),
                     0.65 * rim);
        float3 seen =
            float3(2.0 * normal.z * normal.xy, 2.0 * normal.z * normal.z - 1.0);
        float sky = smoothstep(0.25, 0.75, -seen.y) *
                    (1.0 - smoothstep(0.5, 1.0, -seen.y));
        color.x += (0.07 + 0.25 * rim) * sky;
        float lamp = max(0.0, dot(seen, normalize(float3(-0.62, -0.68, 0.45))));
        float glint = smoothstep(0.93, 0.985, lamp) + 0.25 * pow(lamp, 12.0);
        return lerp(color, float3(0.99, own.yz * 0.1), 0.8 * saturate(glint));
    }

    /* 1 on a line of this half width, and 0 beside it. */
    float line(float distance, float width) {
        return 1.0 - smoothstep(0.0, width, abs(distance));
    }

    /* Every colour here is OKLab until the end, so that mixes stay clean
     * and light can be added to lightness alone. */
    float4 main(SwanFragment f, field d) {
        SwanTheme t = f.theme;
        float scale = f.size.y / d.height; // physical pixels in a logical one
        float zoom = d.zoom * scale;
        float2 p = (f.uv - 0.5) * f.size;
        float2 world = p / zoom + float2(d.cx, d.cy);
        // A loop of the theme's hues, a little richer than for text.
        const float3 rich = float3(1, 1.3, 1.3);
        float3 hues[4] = { toOKLab(t.primary) * rich,
                           toOKLab(t.secondary) * rich,
                           toOKLab(t.accent) * rich, toOKLab(t.info) * rich };
        float3 ink = toOKLab(t.baseContent);
        float3 color = toOKLab(t.base100);

        // Clouds of gas that turn slowly, behind a grid and stars. The
        // further back, the less they move with the view.
        float2 deep = p / (190.0 * scale) + float2(d.cx, d.cy) * d.zoom / 900.0;
        float drift = clouds(deep * 0.7 + float2(0.012 * f.time, 4.0));
        float gas = smoothstep(0.38, 0.85, clouds(deep + 1.6 * drift));
        color =
            lerp(color, lerp(hues[0], hues[1], smoothstep(0.35, 0.65, drift)),
                 0.34 * gas);
        float2 grid = abs(frac(world / 16.0) - 0.5) * 16.0 * zoom;
        color =
            lerp(color, ink, 0.035 * line(min(grid.x, grid.y), 1.5 * scale));
        float2 cell =
            floor(p / (2.0 * scale) + float2(d.cx, d.cy) * d.zoom * 0.05);
        float star =
            hash(cell) > 0.997
                ? 0.5 + 0.5 * sin(f.time * 0.6 + hash(cell + 7.0) * 30.0)
                : 0.0;
        color = lerp(color, ink, 0.45 * star);

        int2 at = clamp(int2(f.uv * float2(24, 16)), 0, int2(23, 15));
        int tile = at.y * 24 + at.x;
        int end = d.first[tile + 1];
        for (int k = d.first[tile]; k < end; k++) {
            int i = d.items[k];
            float2 uv = (world - float2(d.x[i], d.y[i])) / d.r[i];
            float far = length(uv);
            bool selected = i == d.selected;
            bool ringed = selected || i == d.hovered;
            if (far > 2.4 && !ringed)
                continue;

            float heat = d.heat[i];
            float alpha = d.alpha[i];
            float pixels = d.r[i] * zoom;
            float aa = 1.5 / max(pixels, 1.0);
            float hue = float(d.group[i]) / 64.0;
            float3 a = hues[int(hue)];
            float3 b = hues[(int(hue) + 1) % 4];
            float3 own = lerp(a, b, frac(hue));
            float3 next = frac(hue) < 0.5 ? b : a;
            if (d.by_heat != 0) {
                own = toOKLab(t.glow(0.25 + 0.6 * heat * heat));
                next = hues[1];
            }

            // Its shadow, on what is behind it.
            float shade =
                1.0 - smoothstep(0.8, 1.35, length(uv - float2(0.22, 0.3)));
            color.x *= 1.0 - 0.3 * shade * alpha;

            // A halo, and a pulse that quickens with CPU.
            float halo = (0.1 + 0.75 * heat) * exp(-max(0.0, far - 1.0) * 3.2) *
                         (1.0 - smoothstep(1.4, 2.4, far));
            color = lerp(color, own, saturate(halo) * alpha);
            float wave = frac(f.time * (0.15 + heat * 0.6));
            float pulse = heat * heat * (1.0 - wave) *
                          line(far - (1.05 + wave * 1.2), aa * 2.0);
            color = lerp(color, own, pulse * alpha);

            float body = 1.0 - smoothstep(1.0 - aa, 1.0, far);
            if (body > 0.0) {
                float3 normal = float3(uv, sqrt(max(0.0, 1.0 - far * far)));
                // Small ones have no room for a pattern.
                float detail = smoothstep(5.0 * scale, 16.0 * scale, pixels);
                float3 surface = stone(own, next, normal, heat,
                                       float(d.seed[i]) * 0.37, f.time, detail);
                color = lerp(color, surface, body * alpha);
            }

            // Rings for the one under the pointer, and dashed for the selected.
            if (ringed) {
                float ring = selected ? max(1.35, 1.0 + 10.0 * scale / pixels)
                                      : max(1.18, 1.0 + 6.0 * scale / pixels);
                float on = line(far - ring, 2.0 * scale / pixels);
                if (selected)
                    on *= step(0.35, frac(atan2(uv.y, uv.x) / 6.2832 * 12.0 +
                                          f.time * 0.15));
                color = lerp(color, ink, on * alpha);
            }
        }
        return float4(fromOKLab(color), 1);
    });
/* clang-format on */

/* The core ribbon: a row for each core, scrolling between samples. */

struct ribbon {
    float since; /* sw_time of the newest sample; two come a second */
    int cores;
    uint32_t cells[1920]; /* four samples in each, 120 to a core */
};
_Static_assert(sizeof((struct ribbon *)0)->cells == MAX_CORES * RIBBON,
               "as the struct says, which shaders need written as numbers");

/* clang-format off: this too. */
SW_SHADER(
    heatmap,
    float cell(ribbon d, int row, int x) {
        int i = row * 120 + min(x, 119);
        return float((d.cells[i / 4] >> (8 * (i % 4))) & 255) / 255.0;
    }

    float4 main(SwanFragment f, ribbon d) {
        if (d.cores < 1)
            return float4(f.theme.base200, 1);
        float rows = f.uv.y * float(d.cores);
        int row = min(int(rows), d.cores - 1);
        float x = f.uv.x * 119.0 + saturate(2.0 * (f.time - d.since));
        float v = lerp(cell(d, row, int(x)), cell(d, row, int(x) + 1), frac(x));
        // The past cools down, and the newest edge is hot.
        v = 0.06 + 0.86 * v * (0.4 + 0.6 * f.uv.x);
        v += 0.25 * v * exp(-(1.0 - f.uv.x) * f.size.x / 12.0);
        float3 color = f.theme.glow(v);
        if (f.size.y / float(d.cores) > 5.0)
            color =
                lerp(f.theme.base100, color, smoothstep(0.0, 0.12, frac(rows)));
        return float4(color, 1);
    });
/* clang-format on */

/* UI. */

/* Swan repaints only what changed when a div has sw_s.cache and a
 * version. These fold together everything a section shows. */
static uint32_t fold(uint32_t h, uint32_t v) {
    return (h ^ v) * 16777619u;
}

static uint32_t query_version(const struct nebula *n) {
    return hash(n->query);
}

static void memory_text(char *out, size_t size, unsigned long long kib) {
    if (kib >= 1024 * 1024)
        snprintf(out, size, "%.1f GiB", (double)kib / (1024 * 1024));
    else if (kib >= 1024)
        snprintf(out, size, "%.0f MiB", (double)kib / 1024);
    else
        snprintf(out, size, "%llu KiB", kib);
}

/* The tiles an orb and what is around it reach. False if it is out of sight. */
static bool tiles_of(const struct nebula *n, const struct orb *o, int *left,
                     int *top, int *right, int *bottom) {
    float r = o->r * n->zoom, reach = r * 2.4f;
    if (r < 0.01f)
        return false;
    if (o->pid == n->selected || o->pid == n->hovered)
        reach = fmaxf(reach, r + 18); /* rings need room */
    float x = (o->x - n->cx) * n->zoom + n->field_w / 2;
    float y = (o->y - n->cy) * n->zoom + n->field_h / 2;
    if (x + reach < 0 || y + reach < 0 || x - reach > n->field_w ||
        y - reach > n->field_h)
        return false;
    float w = n->field_w / COLUMNS, h = n->field_h / ROWS;
    *left = (int)fmaxf(0, (x - reach) / w);
    *top = (int)fmaxf(0, (y - reach) / h);
    *right = (int)fminf(COLUMNS - 1, (x + reach) / w);
    *bottom = (int)fminf(ROWS - 1, (y + reach) / h);
    return true;
}

static void build_field(const struct nebula *n, struct field *f) {
    f->cx = n->cx;
    f->cy = n->cy;
    f->zoom = n->zoom;
    f->height = n->field_h;
    f->selected = f->hovered = -1;
    f->by_heat = n->heat_colors;

    int order[MAX_ORBS];
    for (int i = 0; i < n->count; i++) {
        int j = i;
        while (j > 0 && n->orbs[order[j - 1]].r > n->orbs[i].r) {
            order[j] = order[j - 1];
            j--;
        }
        order[j] = i;
    }
    for (int k = 0; k < n->count; k++) {
        const struct orb *o = &n->orbs[order[k]];
        f->x[k] = o->x;
        f->y[k] = o->y;
        f->r[k] = o->r;
        f->heat[k] = sqrtf(fminf(1, o->cpu / 100));
        f->alpha[k] = o->alpha * (matches(n, o) ? 1 : 0.12f);
        f->group[k] = (int)(o->group >> 24);
        f->seed[k] = o->pid % 1024;
        if (o->pid == n->selected)
            f->selected = k;
        else if (o->pid == n->hovered)
            f->hovered = k;
    }

    /* Count what each tile has, then fill them. If there is too much, the
     * smallest are left out. */
    int left, top, right, bottom, total = 0, from = n->count;
    int next[TILES + 1] = { 0 };
    while (from > 0) {
        const struct orb *o = &n->orbs[order[from - 1]];
        if (tiles_of(n, o, &left, &top, &right, &bottom)) {
            total += (right - left + 1) * (bottom - top + 1);
            if (total > MAX_ITEMS)
                break;
            for (int y = top; y <= bottom; y++)
                for (int x = left; x <= right; x++)
                    next[y * COLUMNS + x + 1]++;
        }
        from--;
    }
    for (int t = 0; t < TILES; t++)
        next[t + 1] += next[t];
    memcpy(f->first, next, sizeof f->first);
    for (int k = from; k < n->count; k++)
        if (tiles_of(n, &n->orbs[order[k]], &left, &top, &right, &bottom))
            for (int y = top; y <= bottom; y++)
                for (int x = left; x <= right; x++)
                    f->items[next[y * COLUMNS + x]++] = k;
}

static void build_ribbon(const struct nebula *n, struct ribbon *r) {
    r->since = n->cores_at;
    r->cores = n->core_count;
    for (int i = 0; i < MAX_CORES * RIBBON; i += 4) {
        const unsigned char *c = &n->ribbon[0][0] + i;
        r->cells[i / 4] = (uint32_t)c[0] | (uint32_t)c[1] << 8 |
                          (uint32_t)c[2] << 16 | (uint32_t)c[3] << 24;
    }
}

/* The orb under a point in the field, in logical pixels. */
static int pick(const struct nebula *n, float x, float y) {
    float wx = n->cx + (x - n->field_w / 2) / n->zoom;
    float wy = n->cy + (y - n->field_h / 2) / n->zoom;
    for (int i = 0; i < n->count; i++) {
        const struct orb *o = &n->orbs[i];
        if (o->alive && matches(n, o) &&
            hypotf(o->x - wx, o->y - wy) <= fmaxf(o->r, 3 / n->zoom))
            return o->pid;
    }
    return 0;
}

static void select_pid(struct nebula *n, int pid, bool center) {
    n->selected = pid;
    struct orb *o = find(n, pid);
    if (center && o) {
        n->follow = false;
        n->tx = o->x;
        n->ty = o->y;
        n->tzoom = fmaxf(n->tzoom, n->field_h / 2 / (o->r * 6));
    }
}

static int by_memory(const void *a, const void *b) {
    const struct orb *x = *(const struct orb *const *)a,
                     *y = *(const struct orb *const *)b;
    return (y->size_kib > x->size_kib) - (y->size_kib < x->size_kib);
}

static int by_cpu(const void *a, const void *b) {
    const struct orb *x = *(const struct orb *const *)a,
                     *y = *(const struct orb *const *)b;
    return (y->target_cpu > x->target_cpu) - (y->target_cpu < x->target_cpu);
}

/* The living processes that match the filter, biggest first by what the
 * field is sized by. */
static int ranked(const struct nebula *n, const struct orb **list) {
    int count = 0;
    for (int i = 0; i < n->count; i++)
        if (n->orbs[i].alive && matches(n, &n->orbs[i]))
            list[count++] = &n->orbs[i];
    qsort(list, (size_t)count, sizeof *list,
          n->measure == BY_CPU ? by_cpu : by_memory);
    return count;
}

/* Arrow keys: the next or previous process by size. */
static void step_selection(struct nebula *n, int by) {
    const struct orb *list[MAX_ORBS];
    int count = ranked(n, list), at = -1;
    if (!count)
        return;
    for (int i = 0; i < count; i++)
        if (list[i]->pid == n->selected)
            at = i;
    at = at < 0 ? 0 : (at + by + count) % count;
    select_pid(n, list[at]->pid, true);
}

static void steer(sw_ui *ui, struct nebula *n, const sw_pointer *p) {
    if (p->h > 0) {
        n->field_w = p->w;
        n->field_h = p->h;
    }
    n->hovered = p->over ? pick(n, p->x, p->y) : 0;

    /* Drag to pan; a press that barely moves is a click. */
    if (p->down || p->right_down || p->middle_down) {
        n->travel += fabsf(p->dx) + fabsf(p->dy);
        if (p->dx || p->dy) {
            n->follow = false;
            n->cx -= p->dx / n->zoom;
            n->cy -= p->dy / n->zoom;
            n->tx = n->cx;
            n->ty = n->cy;
        }
    }
    if (p->clicked && n->travel < 4)
        select_pid(n, n->hovered, false);
    if (!p->down && !p->right_down && !p->middle_down)
        n->travel = 0;

    if (p->wheel_y && p->h > 0) {
        /* Zoom around the point under the pointer. */
        float wx = n->cx + (p->x - p->w / 2) / n->zoom;
        float wy = n->cy + (p->y - p->h / 2) / n->zoom;
        float old = n->zoom;
        n->zoom = n->tzoom = n->zoom * powf(0.85f, p->wheel_y);
        n->cx = n->tx = wx + (n->cx - wx) * old / n->zoom;
        n->cy = n->ty = wy + (n->cy - wy) * old / n->zoom;
        n->follow = false;
    }

    n->pan_x = sw_key_held(ui, "d") - sw_key_held(ui, "a");
    n->pan_y = sw_key_held(ui, "s") - sw_key_held(ui, "w");
    n->zooming = sw_key_held(ui, "=") - sw_key_held(ui, "-");
    if (sw_shortcut(ui, "right") || sw_shortcut(ui, "down"))
        step_selection(n, 1);
    if (sw_shortcut(ui, "left") || sw_shortcut(ui, "up"))
        step_selection(n, -1);
    if (sw_shortcut(ui, "enter"))
        select_pid(n, n->selected, true);
    if (sw_shortcut(ui, "escape"))
        select_pid(n, 0, false);
    if (sw_shortcut(ui, "f"))
        n->follow = true;
    if (sw_shortcut(ui, "m"))
        size_by(n, (n->measure + 1) % 3);
    if (sw_shortcut(ui, "c"))
        n->heat_colors = !n->heat_colors;
    if (sw_shortcut(ui, "space"))
        n->paused = !n->paused;
}

static void stat(sw_ui *ui, const char *name, const char *value) {
    sw_div(ui, sw_s.flex_row, sw_s.items.center) {
        sw_label(ui, name, sw_s.grow(1), sw_s.text.muted, sw_s.text.sm);
        sw_label(ui, value, sw_s.font.bold);
    }
}

/* Always the same rows, so that nothing moves as the pointer goes from orb to
 * orb. */
static void inspector(sw_ui *ui, struct nebula *n, bool small) {
    char title[32] = "Click an orb, or use the arrows", note[64] = " ";
    char cpu[16] = "-", pss[24] = "-", rss[24] = "-";
    float history[HISTORY] = { 0 };
    int pid = n->hovered ? n->hovered : n->selected;
    const struct orb *o = find(n, pid);

    if (o) {
        int siblings = 0;
        for (int i = 0; i < n->count; i++)
            siblings += n->orbs[i].alive && n->orbs[i].group == o->group;
        snprintf(title, sizeof title, "PID %d%s", o->pid,
                 o->alive ? "" : " (exited)");
        if (!o->has_pss && n->measure == BY_PSS && o->rss_kib)
            strcpy(note, "Another user's process: sized by RSS");
        else if (siblings > 1)
            snprintf(note, sizeof note, "%d processes named so", siblings);
        snprintf(cpu, sizeof cpu, "%.1f%%", o->target_cpu);
        if (o->has_pss)
            memory_text(pss, sizeof pss, o->pss_kib);
        else
            strcpy(pss, "not readable");
        memory_text(rss, sizeof rss, o->rss_kib);
        for (int i = 0; i < HISTORY; i++)
            history[i] = o->history[i];
    }
    sw_div(ui, sw_s.bg.base_200, sw_s.rounded.xl, sw_s.p(3), sw_s.gap(1)) {
        sw_label(ui, o && pid != n->selected ? "Under the pointer" : "Selected",
                 sw_s.text.xs, sw_s.text.muted);
        sw_label(ui, o ? o->name : "Nothing", sw_s.text.lg, sw_s.font.bold,
                 sw_s.truncate);
        sw_label(ui, title, sw_s.text.sm, sw_s.truncate);
        sw_label(ui, note, sw_s.text.xs, sw_s.text.muted, sw_s.truncate);
        stat(ui, "CPU", cpu);
        stat(ui, "Proportional (PSS)", pss);
        stat(ui, "Resident (RSS)", rss);
        if (small)
            continue;
        swc_graph(ui, history, HISTORY, sw_s.bg.primary, sw_s.w_full,
                  sw_s.h(12));
        sw_label(ui, "CPU, last minute", sw_s.text.xs, sw_s.text.muted);
    }
}

/* The top processes by what the field is sized by. */
static void leaders(sw_ui *ui, struct nebula *n) {
    const struct orb *list[MAX_ORBS];
    int count = ranked(n, list);
    bool cpu = n->measure == BY_CPU;
    if (cpu)
        while (count > 0 && list[count - 1]->target_cpu < 0.5f)
            count--;

    sw_label(ui,
             cpu                    ? "BUSIEST"
             : n->measure == BY_PSS ? "LARGEST BY PSS"
                                    : "LARGEST BY RSS",
             sw_s.text.xs, sw_s.text.muted);
    if (!count)
        sw_label(ui, cpu ? "All quiet" : "Nothing yet", sw_s.text.sm,
                 sw_s.text.muted);
    int pick = 0;
    for (int i = 0; i < count && i < TOP; i++) {
        const struct orb *o = list[i];
        char amount[16];
        float share;
        if (cpu) {
            snprintf(amount, sizeof amount, "%.0f%%", o->target_cpu);
            share = fminf(100, o->target_cpu);
        } else {
            memory_text(amount, sizeof amount, o->size_kib);
            share = n->memory.total_kib ? 100.0f * (float)o->size_kib /
                                              (float)n->memory.total_kib
                                        : 0;
        }
        sw_key(ui, (uint64_t)o->pid) {
            sw_div(ui, sw_s.flex_row, sw_s.items.center, sw_s.gap(2)) {
                if (sw_btn(ui, o->name, sw_s.sm,
                           o->pid == n->selected ? sw_s.outline : sw_s.ghost,
                           sw_s.scroll_into_view(o->pid == n->selected),
                           sw_s.text.left, sw_s.flex_1))
                    pick = o->pid;
                sw_progress(ui, share, sw_s.bg.primary, sw_s.w(10));
                sw_label(ui, amount, sw_s.text.xs, sw_s.w(cpu ? 9 : 14),
                         sw_s.text.right);
            }
        }
    }
    if (pick)
        select_pid(n, pick, true);
}

static void sidebar(sw_ui *ui, struct nebula *n, bool small) {
    inspector(ui, n, small);
    /* It scrolls in what is left, rather than make the window's row taller. */
    sw_div(ui, sw_s.flex_1, sw_s.overflow_y_auto)
        leaders(ui, n);
    sw_div(ui, sw_s.flex_row, sw_s.gap(2)) {
        if (sw_btn(ui, n->heat_colors ? "By name" : "By heat", sw_s.sm,
                   sw_s.flex_1))
            n->heat_colors = !n->heat_colors;
        if (sw_btn(ui, "Fit", sw_s.sm, sw_s.flex_1, sw_s.disabled(n->follow)))
            n->follow = true;
        if (sw_btn(ui, n->paused ? "Resume" : "Pause", sw_s.sm, sw_s.flex_1))
            n->paused = !n->paused;
    }
}

static void header(sw_ui *ui, struct nebula *n, bool narrow) {
    char text[520];
    uint32_t version = fold(fold(2166136261u, n->measure), narrow);
    sw_div(ui, sw_s.flex_row, sw_s.items.center, sw_s.gap(3)) {
        sw_div(ui, sw_s.flex_row, sw_s.items.center, sw_s.gap(3), sw_s.grow(1),
               sw_s.cache(version)) {
            sw_label(ui, "Nebula", sw_s.text.xl, sw_s.font.bold);
            static const char *const names[] = { "PSS", "RSS", "CPU" };
            sw_div(ui, sw_s.flex_row, sw_s.gap(1), sw_s.items.center) {
                for (int m = BY_PSS; m <= BY_CPU; m++)
                    if (sw_btn(ui, names[m], sw_s.sm,
                               (int)n->measure == m ? sw_s.outline
                                                    : sw_s.ghost))
                        size_by(n, (enum measure)m);
            }
            snprintf(text, sizeof text, "%s  %s", n->host.hostname,
                     n->host.kernel);
            sw_label(ui, narrow ? "" : text, sw_s.text.sm, sw_s.text.muted,
                     sw_s.grow(1));
            if (!narrow)
                sw_label(ui, "Filter", sw_s.text.sm);
        }
        sw_input(ui, n->query, sizeof n->query, sw_s.w(narrow ? 28 : 48));
        sw_div(ui, sw_s.flex_row, sw_s.cache(1)) {
            if (sw_btn(ui, sw_theme_name(ui), sw_s.outline, sw_s.sm))
                sw_next_theme(ui);
        }
    }
}

static void footer(sw_ui *ui, struct nebula *n, bool narrow) {
    char text[256], used[24], total[24];
    int alive = 0, shown = 0;
    for (int i = 0; i < n->count; i++) {
        alive += n->orbs[i].alive;
        shown += n->orbs[i].alive && matches(n, &n->orbs[i]);
    }
    memory_text(used, sizeof used, n->memory.used_kib);
    memory_text(total, sizeof total, n->memory.total_kib);
    long up = n->uptime.seconds;
    snprintf(
        text, sizeof text,
        "CPU %.0f%%   Memory %s / %s   Load %.2f %.2f %.2f   Up %ldd %ldh %ldm",
        n->cpu_percent, used, total, n->uptime.load[0], n->uptime.load[1],
        n->uptime.load[2], up / 86400, up / 3600 % 24, up / 60 % 60);
    if (narrow)
        snprintf(text, sizeof text, "CPU %.0f%%  Mem %s", n->cpu_percent, used);
    uint32_t version =
        fold(fold(fold(n->samples, n->paused), narrow), query_version(n));
    sw_div(ui, sw_s.flex_row, sw_s.items.center, sw_s.gap(3),
           sw_s.cache(version)) {
        sw_label(ui, text, sw_s.text.sm, sw_s.grow(1));
        if (narrow)
            continue;
        snprintf(text, sizeof text,
                 n->query[0] ? "%d of %d processes" : "%d processes",
                 n->query[0] ? shown : alive, alive);
        sw_label(ui, text, sw_s.text.sm, sw_s.text.muted);
        sw_label(
            ui,
            n->paused ? "Paused" : "Keys: arrows, WASD, +/-, F, M, C, space",
            sw_s.text.xs, sw_s.text_color(n->paused ? SW_WARNING : SW_MUTED));
    }
}

static void draw(sw_ui *ui, void *data) {
    struct nebula *n = data;
    static struct field field; /* large: kept off the stack */
    static struct ribbon ribbon;
    if (n->new_cores)
        n->cores_at = sw_time(ui);
    n->new_cores = false;
    build_field(n, &field);
    build_ribbon(n, &ribbon);
    char text[32];
    sw_rect window = sw_window_rect(ui);
    bool narrow = window.w < 760, small = window.h < 460;

    header(ui, n, narrow);
    sw_pointer p;
    sw_div(ui, sw_s.flex_row, sw_s.flex_1, sw_s.gap(3)) {
        sw_div(ui, sw_s.grow(1), sw_s.gap(2)) {
            sw_shader(ui, orbs, &field, sw_s.grow(1), sw_s.pointer(&p));
            if (small)
                continue;
            sw_div(ui, sw_s.flex_row, sw_s.items.center) {
                snprintf(text, sizeof text, "%d cores", n->core_count);
                sw_label(ui, text, sw_s.text.xs, sw_s.text.muted, sw_s.grow(1));
                sw_label(ui, "a minute of every core", sw_s.text.xs,
                         sw_s.text.muted);
            }
            sw_shader(ui, heatmap, &ribbon, sw_s.h(18));
        }
        uint32_t version = fold(n->samples, small);
        version = fold(version, (uint32_t)n->selected);
        version = fold(version, (uint32_t)n->hovered);
        version = fold(version, n->measure);
        version = fold(version, n->heat_colors);
        version = fold(version, n->paused);
        version = fold(version, n->follow);
        version = fold(version, query_version(n));
        if (!narrow)
            sw_div(ui, sw_s.w(76), sw_s.gap(2), sw_s.cache(version)) {
                sidebar(ui, n, small);
            }
    }
    footer(ui, n, narrow);
    steer(ui, n, &p);
}

static void start(sw_io *io, void *data) {
    (void)data;
    sw_every(io, 500, tick);
}

int main(void) {
    static struct nebula nebula; /* large: kept off the stack */
    nebula.zoom = nebula.tzoom = 4;
    nebula.field_w = 760; /* until the first frame says otherwise */
    nebula.field_h = 480;
    nebula.follow = true;
    nebula.invented = getenv("SWAN_SHOT") != NULL;
    if (nebula.invented) {
        nebula.selected = 413; /* the browser */
    } else {
        swansys_read_host(&nebula.host);
    }
    sw_app app = {
        .name = "nebula",
        .width = 1100,
        .height = 720,
        .state = &nebula,
        .draw = draw,
        .start = start,
        .step = step,
        .steps_per_second = 30,
    };
    int status = sw_run(&app);
    if (!nebula.invented)
        swansys_free_processes(&nebula.table);
    return status;
}
