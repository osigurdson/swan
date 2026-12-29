/* Linux process monitor. Sample Linux metrics on a timer and render a sortable
 * table. */
#define _POSIX_C_SOURCE 200809L
#include "swan-system.h"
#include "swan.h"
#include <errno.h>
#include <glob.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

enum { SAMPLES = 60, PSS_INTERVAL = 5 };
struct metric {
    float history[SAMPLES];
    char value[24], detail[80];
};
enum order { SAVED_ORDER, PSS_FIRST, CPU_FIRST };
struct state {
    enum order order, compare_order;
    struct swansys_processes table;
    unsigned pss_phase;
    size_t page;
    char query[64];
    char (*names)[64];
    size_t saved;
    char path[4096];
    const char *error;
    bool comparing, dirty, save_failed;
    bool incomplete, divide_cpu;
    int cores;
    struct metric cpu, memory;
    struct swansys_cpu counters;
    char uptime[64], load[64];
    char sensor[256], temperature[24];
};

static void record_sample(struct metric *m, float percent) {
    memmove(m->history, m->history + 1, (SAMPLES - 1) * sizeof(float));
    m->history[SAMPLES - 1] = percent;
    snprintf(m->value, sizeof m->value, "%.1f%%", percent);
}

static void read_cpu(struct state *s) {
    struct metric *m = &s->cpu;
    if (!swansys_read_cpu(&s->counters)) {
        strcpy(m->value, "--");
        strcpy(m->detail, "CPU counters unavailable");
        return;
    }
    if (s->counters.ready) {
        record_sample(m, s->counters.percent);
        strcpy(m->detail, "All logical CPUs");
    } else {
        strcpy(m->value, "--");
        strcpy(m->detail, "Sampling...");
    }
}

static void read_memory(struct metric *m) {
    struct swansys_memory mem;
    if (!swansys_read_memory(&mem)) {
        strcpy(m->value, "--");
        strcpy(m->detail, "Memory unavailable");
        return;
    }
    record_sample(m, mem.percent);
    snprintf(m->detail, sizeof m->detail, "%.2f / %.2f GiB",
             mem.used_kib / 1048576.0, mem.total_kib / 1048576.0);
}

static int by_pss(const void *a, const void *b) {
    const struct swansys_process *x = a, *y = b;
    if (x->has_pss != y->has_pss)
        return x->has_pss ? -1 : 1;
    if (x->has_pss && x->pss_kib != y->pss_kib)
        return x->pss_kib > y->pss_kib ? -1 : 1;
    int name = strcmp(x->name, y->name);
    return name ? name : strcmp(x->pid, y->pid);
}

static int by_cpu(const void *a, const void *b) {
    const struct swansys_process *x = a, *y = b;
    if (x->cpu != y->cpu)
        return x->cpu > y->cpu ? -1 : 1;
    return by_pss(a, b);
}

static void sort_rows(struct swansys_process *rows, size_t count,
                      enum order order) {
    if (count > 1 && order != SAVED_ORDER)
        qsort(rows, count, sizeof *rows, order == CPU_FIRST ? by_cpu : by_pss);
}

static bool matches(const struct swansys_process *p, const char *query) {
    if (strstr(p->pid, query))
        return true;
    for (const char *c = p->name; *c; c++)
        if (!strncasecmp(c, query, strlen(query)))
            return true;
    return false;
}

static size_t lookup(const struct state *s, const char *name) {
    for (size_t i = 0; i < s->saved; i++)
        if (!strcmp(s->names[i], name))
            return i;
    return s->saved;
}

// Walking a process's page tables dominates sampling time. Stagger full-list
// reads by PID, but refresh focused results on every sample. Expire hidden
// readings and never reuse a sample after PID reuse.
static void update_pss(const struct state *s, struct swansys_process *p) {
    bool focused = s->comparing || s->query[0];
    bool visible =
        s->comparing ? lookup(s, p->name) < s->saved : matches(p, s->query);
    bool cached = p->pss_age < PSS_INTERVAL;
    if (visible && (focused || !cached ||
                    strtoul(p->pid, NULL, 10) % PSS_INTERVAL == s->pss_phase)) {
        swansys_read_pss(p);
    } else if (!cached)
        p->has_pss = false;
}

static void read_processes(struct state *s) {
    s->incomplete = !swansys_read_processes(&s->table);
    for (size_t i = 0; i < s->table.count; i++)
        update_pss(s, &s->table.items[i]);
    s->pss_phase = (s->pss_phase + 1) % PSS_INTERVAL;
    sort_rows(s->table.items, s->table.count, s->order);
}

static void toggle_name(struct state *s, const char *name) {
    size_t i = lookup(s, name);
    if (i < s->saved) {
        s->saved--;
        memmove(s->names + i, s->names + i + 1,
                (s->saved - i) * sizeof *s->names);
    } else {
        void *names = realloc(s->names, (i + 1) * sizeof *s->names);
        if (!names) {
            s->error = "Out of memory";
            return;
        }
        s->names = names;
        strcpy(s->names[s->saved++], name);
    }
    s->dirty = true;
}

static void load_names(struct state *s) {
    const char *home = getenv("HOME");
    if (!home || !*home ||
        snprintf(s->path, sizeof s->path, "%s/.swan-monitor-compare", home) >=
            (int)sizeof s->path) {
        s->error = "No save path";
        return;
    }
    FILE *file = fopen(s->path, "r");
    if (!file) {
        if (errno != ENOENT)
            s->error = "Cannot read list";
        return;
    }
    char line[66];
    while (fgets(line, sizeof line, file)) {
        line[strcspn(line, "\r\n")] = 0;
        if (strlen(line) >= sizeof *s->names) {
            s->error = "Invalid list";
            break;
        }
        if (*line && lookup(s, line) == s->saved)
            toggle_name(s, line);
        if (s->error)
            break;
    }
    if (ferror(file))
        s->error = "Cannot read list";
    fclose(file);
    s->dirty = false;
}

static void save_names(struct state *s) {
    if (!s->dirty || s->error)
        return;
    char tmp[sizeof s->path + 16];
    snprintf(tmp, sizeof tmp, "%s.XXXXXX", s->path);
    int fd = mkstemp(tmp);
    if (fd < 0) {
        s->save_failed = true;
        return;
    }
    bool ok = true;
    for (size_t i = 0; i < s->saved; i++)
        if (dprintf(fd, "%s\n", s->names[i]) < 0) {
            ok = false;
            break;
        }
    if (close(fd))
        ok = false;
    if (!ok || rename(tmp, s->path)) {
        unlink(tmp);
        s->save_failed = true;
        return;
    }
    s->save_failed = s->dirty = false;
}

// Sum exact process-name matches. An incomplete CPU or PSS sum would
// understate the total, so leave that column unavailable instead.
static struct swansys_process combined(const struct state *s,
                                       const char *name) {
    struct swansys_process row = { .has_pss = true };
    strcpy(row.name, name);
    size_t n = 0;
    for (size_t i = 0; i < s->table.count; i++) {
        const struct swansys_process *p = &s->table.items[i];
        if (strcmp(p->name, name))
            continue;
        n++;
        row.has_pss &= p->has_pss;
        row.pss_kib += p->pss_kib;
        row.cpu = row.cpu < 0 || p->cpu < 0 ? -1 : row.cpu + p->cpu;
    }
    snprintf(row.pid, sizeof row.pid, "%u", (unsigned)n);
    if (!n && s->incomplete)
        strcpy(row.pid, "--");
    if (!n) {
        row.has_pss = false;
        row.cpu = -1;
    }
    return row;
}

static double displayed_cpu(const struct state *s, double cpu) {
    return s->divide_cpu && s->cores > 1 ? cpu / s->cores : cpu;
}

static void sort_header(sw_ui *ui, struct state *s, enum order column,
                        const char *label, int width) {
    enum order *order = s->comparing ? &s->compare_order : &s->order;
    bool selected = *order == column;
    if (sw_btn(ui, label, sw_s.sm, sw_s.w_px(width),
               selected ? sw_s.primary : sw_s.outline)) {
        *order = selected && s->comparing ? SAVED_ORDER : column;
        s->page = 0;
        if (!s->comparing)
            sort_rows(s->table.items, s->table.count, *order);
    }
}

static bool process_row(sw_ui *ui, struct state *s,
                        const struct swansys_process *p) {
    bool narrow = sw_window_rect(ui).w < 500;
    int cpu_width = narrow ? 56 : 84, pss_width = narrow ? 80 : 102,
        action = narrow ? 38 : 72;
    bool clicked = false;
    char pss[32] = "--", cpu[32] = "--";
    if (p && p->cpu >= 0)
        snprintf(cpu, sizeof cpu, "%.1f", displayed_cpu(s, p->cpu));
    if (p && p->has_pss)
        snprintf(pss, sizeof pss, "%.1f", p->pss_kib / 1024.0);
    sw_color color = p ? sw_c.base_content : sw_c.muted;
    sw_div(ui, sw_s.flex_row, sw_s.items.center, sw_s.h(6.5)) {
        sw_label(ui,
                 p              ? p->pid
                 : s->comparing ? "Count"
                                : "PID",
                 sw_s.w_px(narrow ? 46 : 66), sw_s.text.xs,
                 sw_s.text_color(color));
        sw_label(ui, p ? p->name : "Process", sw_s.flex_1, sw_s.truncate,
                 sw_s.text.xs, sw_s.text_color(color));
        if (p) {
            sw_label(ui, cpu, sw_s.w_px(cpu_width), sw_s.text.right,
                     sw_s.text.xs, sw_s.text_color(color));
            sw_label(ui, pss, sw_s.w_px(pss_width), sw_s.text.right,
                     sw_s.text.xs, sw_s.text_color(color));
        } else {
            sort_header(ui, s, CPU_FIRST, "CPU %", cpu_width);
            sort_header(ui, s, PSS_FIRST, "PSS (MiB)", pss_width);
        }
        if (!p)
            sw_label(ui, narrow ? "List" : "Compare", sw_s.text.xs,
                     sw_s.w_px(action), sw_s.text.muted);
        else {
            bool saved = lookup(s, p->name) < s->saved;
            clicked = sw_btn(
                ui, narrow ? (saved ? "-" : "+") : (saved ? "Remove" : "Add"),
                sw_s.sm, sw_s.w_px(action),
                saved ? sw_s.primary : sw_s.outline);
        }
    }
    return clicked;
}

// Key the button by app name in Compare and by PID in the live table.
static uint64_t row_key(const struct swansys_process *p, bool comparing) {
    if (!comparing)
        return strtoull(p->pid, NULL, 10);
    uint64_t key = 1;
    for (const unsigned char *c = (const unsigned char *)p->name; *c; c++)
        key = key * 131 + *c;
    return key | (UINT64_C(1) << 63);
}

static void processes(sw_ui *ui, struct state *s, int per_page) {
    bool narrow = sw_window_rect(ui).w < 500;
    sw_div(ui, sw_s.bg.base_200, sw_s.rounded.xl, sw_s.p(3), sw_s.gap(1)) {
        sw_div(ui, sw_s.flex_row, sw_s.items.center) {
            if (s->comparing) {
                sw_label(ui, "Compare", sw_s.font.bold);
                if (!narrow)
                    sw_label(ui, "Totals by process name", sw_s.text.xs,
                             sw_s.text.muted);
                sw_spacer(ui);
            } else {
                if (!narrow)
                    sw_label(ui, "Processes", sw_s.font.bold);
                if (sw_input(ui, s->query, sizeof s->query, sw_s.flex_1))
                    s->page = 0;
                if (sw_btn(ui, "Clear", sw_s.sm, sw_s.ghost)) {
                    s->query[0] = 0;
                    s->page = 0;
                }
            }
            if (sw_btn(ui,
                       narrow ? (s->divide_cpu ? "All CPUs" : "Per core")
                       : s->divide_cpu ? "Divide by cores: On"
                                       : "Divide by cores: Off",
                       sw_s.sm, s->divide_cpu ? sw_s.primary : sw_s.outline))
                s->divide_cpu = !s->divide_cpu;
        }
        size_t count = s->comparing ? s->saved : 0;
        if (!s->comparing)
            for (size_t i = 0; i < s->table.count; i++)
                if (matches(&s->table.items[i], s->query))
                    count++;
        size_t last = count ? (count - 1) / per_page : 0;
        if (s->page > last)
            s->page = last;
        process_row(ui, s, NULL);
        struct swansys_process *rows = s->table.items;
        if (s->comparing && count) {
            rows = calloc(count, sizeof *rows);
            if (rows) {
                for (size_t i = 0; i < count; i++)
                    rows[i] = combined(s, s->names[i]);
                sort_rows(rows, count, s->compare_order);
            }
        }
        char toggle[64] = { 0 };
        sw_div(ui, sw_s.h_px(per_page * 26), sw_s.gap(0)) {
            if (s->comparing && count && !rows)
                sw_label(ui, "Out of memory");
            else if (!count)
                sw_label(ui,
                         s->comparing
                             ? "Use Add in Processes to save apps here."
                         : s->incomplete ? "Process list unavailable"
                                         : "No matching processes",
                         sw_s.text.xs);
            size_t skip = s->page * per_page, shown = 0;
            size_t limit = s->comparing ? s->saved : s->table.count;
            for (size_t i = 0; rows && i < limit && shown < (size_t)per_page;
                 i++) {
                if (!s->comparing && !matches(&s->table.items[i], s->query))
                    continue;
                if (skip) {
                    skip--;
                    continue;
                }
                const struct swansys_process *p = &rows[i];
                sw_key(ui, row_key(p, s->comparing)) {
                    if (process_row(ui, s, p))
                        strcpy(toggle, p->name);
                }
                shown++;
            }
        }
        if (s->comparing && count)
            free(rows);
        if (*toggle)
            toggle_name(s, toggle);
        char summary[96];
        if (narrow)
            snprintf(summary, sizeof summary, "%zu / %zu", s->page + 1,
                     last + 1);
        else if (s->comparing)
            snprintf(summary, sizeof summary, "%zu saved%s   Page %zu / %zu",
                     s->saved, s->incomplete ? " (partial)" : "", s->page + 1,
                     last + 1);
        else
            snprintf(summary, sizeof summary, "%zu of %zu%s   Page %zu / %zu",
                     count, s->table.count, s->incomplete ? " (partial)" : "",
                     s->page + 1, last + 1);
        sw_div(ui, sw_s.flex_row, sw_s.items.center) {
            sw_label(ui,
                     s->error         ? s->error
                     : s->save_failed ? "Save failed"
                                      : summary,
                     sw_s.text.xs, sw_s.text.muted);
            sw_spacer(ui);
            char mode[48];
            snprintf(mode, sizeof mode, "Compare (%zu)", s->saved);
            if (sw_btn(ui, s->comparing ? "All processes" : mode, sw_s.sm,
                       sw_s.primary)) {
                s->comparing = !s->comparing;
                s->page = 0;
            }
            if (sw_btn(ui, "Back", sw_s.sm, sw_s.outline) && s->page)
                s->page--;
            if (sw_btn(ui, "More", sw_s.sm) && s->page < last)
                s->page++;
        }
    }
}

// Sensor numbers vary across machines. Prefer a CPU package or die
// over a control temperature, then try CPU thermal zones.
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

static bool sample(sw_io *io, void *data) {
    (void)io;
    struct state *s = data;
    save_names(s);
    read_cpu(s);
    float celsius;
    if (s->sensor[0] && swansys_read_temperature(&celsius, s->sensor))
        snprintf(s->temperature, sizeof s->temperature, "%.0f°C", celsius);
    else
        s->temperature[0] = 0;
    s->cores = 1;
    read_processes(s);
    read_memory(&s->memory);
    struct swansys_uptime info;
    if (swansys_read_uptime(&info)) {
        s->cores = info.cores;
        long minutes = info.seconds / 60;
        snprintf(s->uptime, sizeof s->uptime, "%ldd %ldh %ldm", minutes / 1440,
                 minutes / 60 % 24, minutes % 60);
        snprintf(s->load, sizeof s->load, "%.2f", info.load[0]);
    } else {
        strcpy(s->uptime, "--");
        strcpy(s->load, "--");
    }
    return true;
}

static void chart(sw_ui *ui, const char *name, const struct metric *m,
                  sw_color color, const char *temperature) {
    sw_div(ui, sw_s.flex_1, sw_s.p(3.5), sw_s.bg.base_200, sw_s.rounded.xl) {
        sw_div(ui, sw_s.flex_row, sw_s.items.center) {
            sw_label(ui, name, sw_s.font.bold, sw_s.text.lg);
            if (temperature && *temperature)
                sw_label(ui, temperature, sw_s.font.bold);
            if (sw_window_rect(ui).w >=
                (temperature && *temperature ? 480 : 420))
                sw_label(ui, m->detail, sw_s.text.xs, sw_s.text.muted);
            sw_spacer(ui);
            sw_label(ui, m->value, sw_s.text._2xl, sw_s.font.bold,
                     sw_s.text_color(color));
        }
        swc_graph(ui, m->history, SAMPLES, sw_s.dotted, sw_s.w_full,
                  sw_s.flex_1, sw_s.bg_color(color));
    }
}

static void theme_controls(sw_ui *ui) {
    const char *name = sw_theme_name(ui);
    int current = -1, count = 0;
    for (const char *item; (item = sw_theme_at(count)); count++)
        if (!strcmp(item, name))
            current = count;
    if (current < 0 || !count)
        return;
    char label[48];
    snprintf(label, sizeof label, "Theme · %s", name);
    if (sw_btn(ui, label, sw_s.sm, sw_s.ghost, sw_s.outline))
        sw_set_theme(ui, sw_theme_at((current + 1) % count));
}

static void draw(sw_ui *ui, void *data) {
    struct state *s = data;
    sw_rect window = sw_window_rect(ui);
    bool compact = window.h < 600;
    if (compact) {
        sw_div(ui, sw_s.flex_row, sw_s.bg.base_200, sw_s.rounded.lg, sw_s.p(2),
               sw_s.items.center) {
            sw_label(ui, "CPU", sw_s.font.bold);
            sw_label(ui, s->cpu.value, sw_s.text.primary, sw_s.font.bold);
            if (s->temperature[0] && window.w >= 320)
                sw_label(ui, s->temperature, sw_s.font.bold);
            sw_spacer(ui);
            sw_label(ui, "Memory", sw_s.font.bold);
            sw_label(ui, s->memory.value, sw_s.text.accent, sw_s.font.bold);
        }
    } else {
        sw_div(ui, sw_s.flex_row, sw_s.items.center) {
            sw_label(ui, "Processes", sw_s.text.xl, sw_s.font.bold);
            sw_spacer(ui);
            sw_label(ui, window.w < 420 ? "60 s" : "Last 60 seconds",
                     sw_s.text.xs, sw_s.text.muted);
        }
        chart(ui, "CPU", &s->cpu, sw_c.primary, s->temperature);
        chart(ui, "Memory", &s->memory, sw_c.accent, NULL);
    }
    bool details = window.h >= 410 && window.w >= 400;
    if (details)
        sw_div(ui, sw_s.flex_row, sw_s.items.center) {
            sw_label(ui, "Uptime", sw_s.text.muted);
            sw_label(ui, s->uptime, sw_s.font.bold);
            sw_spacer(ui);
            sw_label(ui, "Load (1 min)", sw_s.text.muted);
            sw_label(ui, s->load, sw_s.font.bold);
        }
    // Reserve room for the summary, controls, footer and root padding.
    int per_page = compact ? (window.h - 230 - (details ? 28 : 0)) / 26 : 6;
    if (per_page < 1)
        per_page = 1;
    processes(ui, s, per_page);
    if (compact)
        sw_spacer(ui);
    sw_div(ui, sw_s.flex_row, sw_s.w_full, sw_s.items.center) {
        sw_label(ui, "Swan system monitor", sw_s.text.xs, sw_s.text.muted);
        sw_spacer(ui);
        theme_controls(ui);
    }
}

static void start(sw_io *io, void *data) {
    (void)data;
    sw_every(io, 1000, sample);
}

int main(void) {
    struct state state = { .order = PSS_FIRST };
    sw_app app = {
        .name = "processes",
        .width = 660,
        .height = 700,
        .state = &state,
        .draw = draw,
        .start = start,
        .theme = "catppuccin",
    };
    load_names(&state);
    find_sensor(&state, "/sys/class/hwmon/hwmon*/temp*_label", "label",
                "input");
    if (!state.sensor[0])
        find_sensor(&state, "/sys/class/thermal/thermal_zone*/type", "type",
                    "temp");
    int result = sw_run(&app);
    save_names(&state);
    if (state.dirty)
        fprintf(stderr, "Could not save compare list\n");
    free(state.names);
    swansys_free_processes(&state.table);
    return result;
}
