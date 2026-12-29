/* Live Linux system dashboard. A timer gathers samples and draw presents them.
 */
#define _GNU_SOURCE
#include "swan-system.h"
#include "swan.h"
#include <glob.h>
#include <math.h>
#include <mntent.h>
#include <net/if.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

enum { HISTORY = 120, MAX_CORES = 64, MAX_DISKS = 3, MAX_INTERFACES = 32 };

struct interface {
    unsigned index;
    struct swansys_network sample;
};

struct disk {
    char mount[48];
    double used, size; /* bytes */
};

struct state {
    char host[64], kernel[64], uptime[32], clock[8];

    /* CPU utilization for the whole machine and each logical CPU. */
    int cores_count, online, samples;
    struct swansys_cpu cpu;
    struct swansys_cpu cores[MAX_CORES];
    float busy[HISTORY];
    float core[MAX_CORES];

    /* Memory in KiB. */
    unsigned long long mem_total, mem_used, mem_available;
    unsigned long long swap_total, swap_used;
    float mem[HISTORY];

    /* Network in bytes per second, summed over every interface but lo. */
    struct interface interfaces[MAX_INTERFACES];
    bool network_ready;
    float rx[HISTORY], tx[HISTORY];

    double load[3];
    float load_history[HISTORY];

    struct disk disks[MAX_DISKS];
    int disk_count;

    int temp; /* package temperature in °C, or -1 */
    char sensor[256];
};

/* Reading the system. */

static void push(float *history, float value) {
    memmove(history, history + 1, sizeof *history * (HISTORY - 1));
    history[HISTORY - 1] = value;
}

static void read_cpu(struct state *s, bool record) {
    swansys_read_cpu(&s->cpu);
    size_t count = swansys_read_cores(s->cores, MAX_CORES);
    s->cores_count = (int)(count < MAX_CORES ? count : MAX_CORES);
    if (record)
        push(s->busy, s->cpu.ready ? s->cpu.percent : 0);
    for (int i = 0; i < s->cores_count; i++)
        s->core[i] = s->cores[i].ready ? s->cores[i].percent : 0;
}

static void read_memory(struct state *s) {
    struct swansys_memory m;
    if (!swansys_read_memory(&m))
        return;
    s->mem_total = m.total_kib;
    s->mem_used = m.used_kib;
    s->mem_available = m.available_kib;
    s->swap_total = m.swap_total_kib;
    s->swap_used = m.swap_used_kib;
    push(s->mem, m.percent);
}

static void read_network(struct state *s, bool record) {
    struct if_nameindex *interfaces = if_nameindex();
    struct interface next[MAX_INTERFACES] = { 0 };
    size_t count = 0;
    double rx = 0, tx = 0;
    s->network_ready = false;
    for (struct if_nameindex *it = interfaces;
         it && it->if_index && count < MAX_INTERFACES; it++) {
        if (!strcmp(it->if_name, "lo"))
            continue;
        struct interface *entry = &next[count++];
        entry->index = it->if_index;
        for (size_t i = 0; i < MAX_INTERFACES; i++) {
            if (s->interfaces[i].index == it->if_index) {
                entry->sample = s->interfaces[i].sample;
                break;
            }
        }
        if (swansys_read_network(&entry->sample, it->if_name) &&
            entry->sample.ready) {
            rx += entry->sample.rx_bytes_per_second;
            tx += entry->sample.tx_bytes_per_second;
            s->network_ready = true;
        }
    }
    if (interfaces)
        if_freenameindex(interfaces);
    memcpy(s->interfaces, next, sizeof next);
    if (record) {
        push(s->rx, (float)rx);
        push(s->tx, (float)tx);
    }
}

static void read_disks(struct state *s) {
    FILE *file = setmntent("/proc/mounts", "r");
    s->disk_count = 0;
    if (!file)
        return;
    static const char *const types[] = { "ext4",  "ext3",     "btrfs",  "xfs",
                                         "f2fs",  "vfat",     "zfs",    "exfat",
                                         "ntfs3", "bcachefs", "overlay" };
    char seen[MAX_DISKS][256];
    struct mntent entry;
    char buffer[4096];
    while (s->disk_count < MAX_DISKS &&
           getmntent_r(file, &entry, buffer, sizeof buffer)) {
        bool supported = false, duplicate = false;
        for (size_t i = 0; i < sizeof types / sizeof *types; i++)
            supported |= !strcmp(types[i], entry.mnt_type);
        for (int i = 0; i < s->disk_count; i++)
            duplicate |= !strcmp(seen[i], entry.mnt_fsname);
        struct swansys_disk disk;
        if (!supported || duplicate ||
            strlen(entry.mnt_fsname) >= sizeof seen[0] ||
            !swansys_read_disk(&disk, entry.mnt_dir) || !disk.total_bytes)
            continue;
        strcpy(seen[s->disk_count], entry.mnt_fsname);
        struct disk *d = &s->disks[s->disk_count++];
        snprintf(d->mount, sizeof d->mount, "%.47s", entry.mnt_dir);
        d->used = disk.used_bytes;
        d->size = disk.total_bytes;
    }
    endmntent(file);
}

static void find_sensor(struct state *s, const char *pattern,
                        const char *suffix, const char *reading) {
    int best = 0;
    glob_t files = { 0 };
    glob(pattern, 0, NULL, &files);
    for (size_t j = 0; j < files.gl_pathc; j++) {
        const char *path = files.gl_pathv[j];
        FILE *f = fopen(path, "r");
        if (!f)
            continue;
        char label[64] = "";
        bool ok = fgets(label, sizeof label, f) != NULL;
        fclose(f);
        if (!ok)
            continue;
        label[strcspn(label, "\n")] = 0;
        int rank = 0;
        if (!strncmp(label, "Package id ", 11) || !strcmp(label, "Tdie"))
            rank = 3;
        else if (!strcmp(label, "Tctl"))
            rank = 2;
        else if (!strcmp(label, "CPU") || !strcmp(label, "x86_pkg_temp") ||
                 !strcmp(label, "cpu-thermal") || !strcmp(label, "cpu_thermal"))
            rank = 1;
        if (rank <= best)
            continue;
        char input[sizeof s->sensor];
        int prefix = strlen(path) - strlen(suffix);
        int n = snprintf(input, sizeof input, "%.*s%s", prefix, path, reading);
        if (n < 0 || (size_t)n >= sizeof input || access(input, R_OK))
            continue;
        strcpy(s->sensor, input);
        best = rank;
    }
    globfree(&files);
}

static void read_misc(struct state *s) {
    struct swansys_uptime u;
    if (swansys_read_uptime(&u)) {
        s->load[0] = u.load[0];
        s->load[1] = u.load[1];
        s->load[2] = u.load[2];
        s->online = u.cores;
        push(s->load_history, (float)u.load[0]);
        long m = u.seconds / 60, h = m / 60, d = h / 24;
        snprintf(s->uptime, sizeof s->uptime,
                 d ? "up %ldd %ldh" : "up %ldh %ldm", d ? d : h,
                 d ? h % 24 : m % 60);
    }
    time_t t = time(NULL);
    struct tm tm;
    if (localtime_r(&t, &tm))
        strftime(s->clock, sizeof s->clock, "%H:%M", &tm);
    float temp;
    s->temp = s->sensor[0] && swansys_read_temperature(&temp, s->sensor)
                  ? (int)temp
                  : -1;
}

static bool sample(sw_io *io, void *data) {
    (void)io;
    struct state *s = data;

    read_cpu(s, true);
    read_memory(s);
    read_network(s, true);
    read_misc(s);
    if (s->samples % 10 == 0) {
        read_disks(s);
    }
    s->samples = (s->samples + 1) % 10;
    return true;
}

/* Formatting. */

static void format_bytes(char *out, size_t size, double bytes,
                         const char *suffix) {
    static const char *const units[] = { "B", "KB", "MB", "GB", "TB" };
    int u = 0;

    while (bytes >= 1000 && u < 4) { /* decimal, like df -H */
        bytes /= 1000;
        u++;
    }
    snprintf(out, size, bytes < 10 && u ? "%.1f %s%s" : "%.0f %s%s", bytes,
             units[u], suffix);
}

static void format_gib(char *out, size_t size, double kib) {
    snprintf(out, size, "%.1f GiB", kib / (1024.0 * 1024.0));
}

/* A round number at or above v for a chart's top: 1, 2 or 5 times 10^n. */
static float nice_max(float v) {
    if (v <= 1) {
        return 1;
    }
    float p = powf(10, floorf(log10f(v)));
    float steps[] = { 1, 2, 5, 10 };
    for (int i = 0; i < 4; i++) {
        if (v <= steps[i] * p) {
            return steps[i] * p;
        }
    }
    return 10 * p;
}

/* Drawing. Every chart is a stock swc_graph (values 0 to 100) and every
 * meter a sw_progress. */

/* A raised panel's styles. A macro, so every card can share them. */
#define CARD sw_s.p(4), sw_s.gap(2.5), sw_s.bg.base_200, sw_s.rounded.xl

#define MUTED sw_s.text.muted, sw_s.text.sm

/* Scale values to 0-100 of max, for swc_graph. */
static void scale(float *out, const float *in, int count, float max) {
    for (int i = 0; i < count; i++) {
        out[i] = 100 * in[i] / max;
    }
}

/* The top of a network chart: the busiest second in the window, rounded
 * up, so down and up share one scale. */
static float net_max(const struct state *s, int from) {
    float max = 1;
    for (int i = from; i < HISTORY; i++) {
        max = fmaxf(max, fmaxf(s->rx[i], s->tx[i]));
    }
    return nice_max(max);
}

/* A headline number with a one-minute graph under it. */
struct tile {
    const char *name;
    char value[32], detail[64];
    float minute[60];
    sw_color color;
};

static void tile(sw_ui *ui, const struct tile *t) {
    sw_div(ui, CARD, sw_s.gap(1)) {
        sw_label(ui, t->name, MUTED);
        sw_label(ui, t->value, sw_s.text.xl, sw_s.font.bold);
        if (sw_xs(ui))
            sw_label(ui, t->detail, MUTED, sw_s.truncate);
        swc_graph(ui, t->minute, 60, sw_s.w_full, sw_s.h(8),
                  sw_s.bg_color(t->color));
    }
}

static void header(sw_ui *ui, struct state *s) {
    char sub[160];

    snprintf(sub, sizeof sub, "%s  \u00b7  %s  \u00b7  %d threads", s->kernel,
             s->uptime, s->online);
    sw_div(ui, sw_s.flex_row, sw_s.items.center, sw_s.px(1), sw_s.gap(3)) {
        sw_div(ui, sw_s.gap(0.5)) {
            sw_label(ui, s->host, sw_s.text.xl, sw_s.font.bold);
            if (sw_sm(ui))
                sw_label(ui, sub, MUTED);
        }
        sw_spacer(ui);
        if (sw_xs(ui)) {
            sw_div(ui, sw_s.flex_row, sw_s.gap(1.5), sw_s.px(3), sw_s.py(1.5),
                   sw_s.items.center, sw_s.bg.base_200, sw_s.rounded.full) {
                sw_label(ui, "\uf111", sw_s.text.success);
                sw_label(ui, "Live");
            }
        }
        sw_label(ui, s->clock, sw_s.text.lg, sw_s.font.bold);
        if (sw_btn(ui, sw_theme_name(ui), sw_s.sm, sw_s.outline,
                   sw_s.w_px(110)))
            sw_next_theme(ui);
    }
}

static void tiles(sw_ui *ui, struct state *s) {
    const int last = HISTORY - 1, minute = HISTORY - 60;
    struct tile t[4] = {
        { .name = "CPU", .color = sw_c.primary },
        { .name = "Memory", .color = sw_c.secondary },
        { .name = "Network", .color = sw_c.accent },
        { .name = "Load", .color = sw_c.info },
    };
    char a[24], b[24];

    snprintf(t[0].value, sizeof t[0].value, "%.0f%%", s->busy[last]);
    if (!s->cpu.ready)
        strcpy(t[0].value, "--");
    if (s->temp >= 0)
        snprintf(t[0].detail, sizeof t[0].detail, "%d°C package", s->temp);
    else
        strcpy(t[0].detail, "All logical CPUs");
    memcpy(t[0].minute, s->busy + minute, sizeof t[0].minute);

    format_gib(b, sizeof b, (double)s->mem_total);
    snprintf(t[1].value, sizeof t[1].value, "%.0f%%", s->mem[last]);
    snprintf(t[1].detail, sizeof t[1].detail, "%.1f of %s",
             (double)s->mem_used / (1024.0 * 1024.0), b);
    memcpy(t[1].minute, s->mem + minute, sizeof t[1].minute);

    format_bytes(a, sizeof a, s->rx[last], "/s");
    snprintf(t[2].value, sizeof t[2].value, "\u2193 %s", a);
    if (!s->network_ready)
        strcpy(t[2].value, "--");
    format_bytes(a, sizeof a, s->tx[last], "/s");
    snprintf(t[2].detail, sizeof t[2].detail, "\u2191 %s up", a);
    scale(t[2].minute, s->rx + minute, 60, net_max(s, minute));

    snprintf(t[3].value, sizeof t[3].value, "%.2f", s->load[0]);
    snprintf(t[3].detail, sizeof t[3].detail, "5m %.2f · 15m %.2f", s->load[1],
             s->load[2]);
    scale(t[3].minute, s->load_history + minute, 60,
          nice_max((float)(s->cores_count ? s->cores_count : 1)));

    /* grid-cols-2 md:grid-cols-4 */
    sw_div(ui, sw_s.grid_cols(sw_md(ui) ? 4 : 2), sw_s.gap(3)) {
        for (int i = 0; i < 4; i++)
            tile(ui, &t[i]);
    }
}

/* A title on the left, a muted note on the right. */
static void title(sw_ui *ui, const char *name, const char *note) {
    sw_div(ui, sw_s.flex_row, sw_s.items.center) {
        sw_label(ui, name, sw_s.font.bold);
        sw_spacer(ui);
        sw_label(ui, note, MUTED);
    }
}

/* A labelled graph: the scale's top and bottom down the left. The height is
 * the least it takes: it grows when the window has room. */
static void chart(sw_ui *ui, const float *values, int count, const char *top,
                  sw_color color) {
    sw_div(ui, sw_s.flex_row, sw_s.h(16), sw_s.grow(1)) {
        sw_div(ui, sw_s.justify.between, sw_s.w(17)) {
            sw_label(ui, top, MUTED, sw_s.text.right, sw_s.w_full);
            sw_label(ui, "0", MUTED, sw_s.text.right, sw_s.w_full);
        }
        swc_graph(ui, values, count, sw_s.flex_1, sw_s.h_full,
                  sw_s.bg_color(color));
    }
}

static void time_axis(sw_ui *ui) {
    sw_div(ui, sw_s.flex_row) {
        sw_label(ui, "", sw_s.w(17));
        sw_label(ui, "2 min ago", MUTED);
        sw_spacer(ui);
        sw_label(ui, "now", MUTED);
    }
}

static void cpu_card(sw_ui *ui, struct state *s, int grow) {
    char note[48];

    snprintf(note, sizeof note, "All logical CPUs");
    sw_div(ui, CARD, sw_s.grow(grow)) {
        title(ui, "CPU usage", note);
        chart(ui, s->busy, HISTORY, "100%", sw_c.primary);
        time_axis(ui);
    }
}

static void cores_card(sw_ui *ui, struct state *s, int grow) {
    char note[32], busiest[32];
    int top = 0, busy = 0;

    for (int i = 0; i < s->cores_count; i++) {
        top = s->core[i] > s->core[top] ? i : top;
        busy += s->core[i] >= 50;
    }
    snprintf(note, sizeof note, "%d of %d over 50%%", busy, s->cores_count);
    snprintf(busiest, sizeof busiest, "cpu%d at %.0f%%", top, s->core[top]);
    sw_div(ui, CARD, sw_s.grow(grow)) {
        title(ui, "Per core", note);
        swc_graph(ui, s->core, s->cores_count, sw_s.w_full, sw_s.h(16),
                  sw_s.grow(1), sw_s.bg.primary);
        sw_div(ui, sw_s.flex_row) {
            sw_label(ui, "Busiest", MUTED);
            sw_spacer(ui);
            sw_label(ui, busiest, sw_s.text.sm, sw_s.font.bold);
        }
    }
}

static void network_card(sw_ui *ui, struct state *s, int grow) {
    float max = net_max(s, 0), rx[HISTORY], tx[HISTORY];
    char top[24], down[40], up[40], rate[24];

    scale(rx, s->rx, HISTORY, max);
    scale(tx, s->tx, HISTORY, max);
    format_bytes(top, sizeof top, max, "/s");
    format_bytes(rate, sizeof rate, s->rx[HISTORY - 1], "/s");
    snprintf(down, sizeof down, "\u2193 Down  %s", rate);
    format_bytes(rate, sizeof rate, s->tx[HISTORY - 1], "/s");
    snprintf(up, sizeof up, "\u2191 Up  %s", rate);

    sw_div(ui, CARD, sw_s.grow(grow)) {
        title(ui, "Network", "one scale for both");
        sw_label(ui, down, sw_s.text.sm);
        chart(ui, rx, HISTORY, top, sw_c.accent);
        sw_label(ui, up, sw_s.text.sm);
        chart(ui, tx, HISTORY, top, sw_c.info);
        time_axis(ui);
    }
}

/* A name and a value over a thin bar. */
static void meter(sw_ui *ui, const char *name, const char *value, float percent,
                  sw_color color) {
    sw_div(ui, sw_s.gap(1.5)) {
        sw_div(ui, sw_s.flex_row) {
            sw_label(ui, name, sw_s.text.sm, sw_s.truncate);
            sw_spacer(ui);
            sw_label(ui, value, MUTED);
        }
        sw_progress(ui, percent, sw_s.w_full, sw_s.h(1.5),
                    sw_s.bg_color(color));
    }
}

static void memory_card(sw_ui *ui, struct state *s) {
    double total = s->mem_total ? (double)s->mem_total : 1;
    char a[24], b[24], value[64];

    sw_div(ui, CARD, sw_s.flex_1, sw_s.gap(3.5)) {
        format_gib(a, sizeof a, total);
        title(ui, "Memory", a);

        format_gib(a, sizeof a, (double)s->mem_used);
        meter(ui, "Used", a, (float)(100 * s->mem_used / total),
              sw_c.secondary);
        format_gib(a, sizeof a, s->mem_available);
        meter(ui, "Available", a, (float)(100 * s->mem_available / total),
              sw_c.secondary);
        if (s->swap_total) {
            format_gib(a, sizeof a, (double)s->swap_used);
            format_gib(b, sizeof b, (double)s->swap_total);
            snprintf(value, sizeof value, "%s of %s", a, b);
            meter(ui, "Swap", value,
                  (float)(100.0 * s->swap_used / s->swap_total),
                  sw_c.secondary);
        }
    }
}

static void disks_card(sw_ui *ui, struct state *s) {
    char note[16];

    snprintf(note, sizeof note, "%d mounted", s->disk_count);
    sw_div(ui, CARD, sw_s.flex_1, sw_s.gap(3.5)) {
        title(ui, "Disks", note);
        for (int i = 0; i < s->disk_count; i++) {
            const struct disk *d = &s->disks[i];
            float pct = (float)(100 * d->used / d->size);
            char used[24], size[24], value[56];
            format_bytes(used, sizeof used, d->used, "");
            format_bytes(size, sizeof size, d->size, "");
            snprintf(value, sizeof value, "%s / %s", used, size);
            /* Status colours only when a disk is nearly full. */
            meter(ui, d->mount, value, pct,
                  pct >= 95   ? sw_c.error
                  : pct >= 85 ? sw_c.warning
                              : sw_c.primary);
        }
    }
}

/* A tile in a tiling compositor can be very small: show what matters. */
static void draw_tiny(sw_ui *ui, const struct state *s) {
    char cpu[16];

    snprintf(cpu, sizeof cpu, "%.0f%%", s->busy[HISTORY - 1]);
    sw_div(ui, sw_s.grow(1), sw_s.gap(0), sw_s.items.center,
           sw_s.justify.center) {
        sw_label(ui, s->cpu.ready ? cpu : "--", sw_s.text.xl, sw_s.font.bold);
        sw_label(ui, "CPU", sw_s.text.muted, sw_s.text.xs);
    }
}

/* Each card is written once, and the window's width picks the direction of
 * the rows around them. When the cards don't fit, they scroll. */
static void draw(sw_ui *ui, void *data) {
    struct state *s = data;

    if (sw_tiny(ui)) {
        draw_tiny(ui, s);
        return;
    }
    header(ui, s);
    sw_div(ui, sw_s.flex_1, sw_s.gap(3), sw_s.overflow_y_auto) {
        tiles(ui, s);
        sw_div(ui, sw_sm(ui) ? sw_s.flex_row : sw_s.flex_col, sw_s.grow(1),
               sw_s.gap(3)) {
            cpu_card(ui, s, 2);
            cores_card(ui, s, 1);
        }
        sw_div(ui, sw_lg(ui) ? sw_s.flex_row : sw_s.flex_col, sw_s.grow(1),
               sw_s.gap(3)) {
            network_card(ui, s, 1);
            sw_div(ui, sw_sm(ui) ? sw_s.flex_row : sw_s.flex_col, sw_s.grow(1),
                   sw_s.gap(3)) {
                memory_card(ui, s);
                disks_card(ui, s);
            }
        }
    }
}

static void start(sw_io *io, void *data) {
    (void)data;
    sw_every(io, 1000, sample);
}

int main(void) {
    static struct state state = { .host = "System dashboard" };

    struct swansys_host host = { 0 };
    if (swansys_read_host(&host)) {
        snprintf(state.host, sizeof state.host, "%.63s", host.hostname);
        snprintf(state.kernel, sizeof state.kernel, "%.63s", host.kernel);
    }
    /* A first reading, so the next one has something to compare with. */
    read_cpu(&state, false);
    read_network(&state, false);
    find_sensor(&state, "/sys/class/hwmon/hwmon*/temp*_label", "label",
                "input");
    if (!state.sensor[0])
        find_sensor(&state, "/sys/class/thermal/thermal_zone*/type", "type",
                    "temp");

    sw_app app = {
        .name = "dashboard",
        .width = 1080,
        .height = 720,
        .state = &state,
        .draw = draw,
        .start = start,
    };
    return sw_run(&app);
}
