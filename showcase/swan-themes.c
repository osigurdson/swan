/* Choose the theme of every Swan app that doesn't have one of its own.
 *
 *     swan-themes               pick one in a window
 *     swan-themes list          the names, one on each line
 *     swan-themes current       the one in use
 *     swan-themes set nord      use this one
 *
 * They are Swan's own themes, and those in ~/.config/swan/themes: a folder
 * each, with an Omarchy colors.toml in it. As Omarchy does, this puts the
 * theme in ~/.local/state/swan/current/theme, where running apps notice it. */
#define _GNU_SOURCE
#include "swan-icons.h"
#include "swan.h"
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <ftw.h>
#include <limits.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

struct theme {
    char name[64];
    char *file; /* its colors.toml, or NULL if it is built in */
    sw_theme theme;
};

struct picker {
    struct theme *themes;
    int count;
    int selected; /* shown in this window, or -1 */
    char current[64], error[PATH_MAX + 256];
    bool chosen; /* current is from here, and not from Omarchy */
    char query[64], filtered[64]; /* and what is filtered already */

    /* For the preview's controls. */
    int volume, size, tab;
    bool wifi, start;
    char text[32];
};

/* Files. */

static bool join(char *out, const char *fmt, ...)
    __attribute__((format(printf, 2, 3)));
/* A path, or false and an empty one if it is too long. */
static bool join(char *out, const char *fmt, ...) {
    va_list args;
    va_start(args, fmt);
    int len = vsnprintf(out, PATH_MAX, fmt, args);
    va_end(args);
    if (len >= 0 && len < PATH_MAX)
        return true;
    *out = 0;
    return false;
}

/* A folder from the XDG variables, or where it is without them. */
static bool xdg_dir(char *out, const char *variable, const char *fallback) {
    const char *dir = getenv(variable), *home = getenv("HOME");
    *out = 0;
    if (dir && *dir == '/')
        return join(out, "%s", dir);
    return home && *home == '/' && join(out, "%s/%s", home, fallback);
}

static bool make_dirs(const char *path) {
    char part[PATH_MAX];
    if (!join(part, "%s", path))
        return false;
    for (char *p = part + 1;; p++) {
        char c = *p;
        if (c && c != '/')
            continue;
        *p = 0;
        if (mkdir(part, 0755) != 0 && errno != EEXIST)
            return false;
        *p = c;
        if (!c)
            return true;
    }
}

static int remove_one(const char *path, const struct stat *st, int kind,
                      struct FTW *at) {
    (void)st;
    (void)kind;
    (void)at;
    return remove(path);
}

/* Remove a folder and what is in it, but not what its links lead to. */
static bool remove_dir(const char *path) {
    return nftw(path, remove_one, 8, FTW_DEPTH | FTW_PHYS) == 0 ||
           access(path, F_OK) != 0;
}

static bool copy_file(const char *from, const char *to) {
    FILE *in = fopen(from, "rb"), *out = in ? fopen(to, "wb") : NULL;
    bool ok = out;
    char bytes[4096];
    size_t n;
    while (ok && (n = fread(bytes, 1, sizeof bytes, in)) > 0)
        ok = fwrite(bytes, 1, n, out) == n;
    if (in) {
        ok = ok && !ferror(in);
        fclose(in);
    }
    return (!out || fclose(out) == 0) && ok;
}

static bool write_name(const char *path, const char *name) {
    FILE *f = fopen(path, "w");
    if (!f)
        return false;
    bool ok = fprintf(f, "%s\n", name) > 0;
    return fclose(f) == 0 && ok;
}

static bool read_name(const char *folder, char name[64]) {
    char path[PATH_MAX];
    if (!join(path, "%s/theme/colors.toml", folder) ||
        access(path, R_OK) != 0 || !join(path, "%s/theme.name", folder))
        return false;
    FILE *f = fopen(path, "r");
    if (!f)
        return false;
    if (!fgets(name, 64, f))
        *name = 0;
    fclose(f);
    name[strcspn(name, "\r\n")] = 0;
    return *name;
}

/* Which theme apps follow now. Returns whether it was chosen here. */
static bool find_current(char name[64]) {
    char base[PATH_MAX], folder[PATH_MAX];
    const char *home = getenv("HOME");

    if (xdg_dir(base, "XDG_STATE_HOME", ".local/state") &&
        join(folder, "%s/swan/current", base) && read_name(folder, name))
        return true;
    if (home && ((join(folder, "%s/.local/state/omarchy/current", home) &&
                  read_name(folder, name)) ||
                 (join(folder, "%s/.config/omarchy/current", home) &&
                  read_name(folder, name))))
        return false;
    strcpy(name, "dark");
    return false;
}

/* The themes there are. */

static struct theme *find(struct picker *s, const char *name) {
    for (int i = 0; i < s->count; i++)
        if (strcmp(s->themes[i].name, name) == 0)
            return &s->themes[i];
    return NULL;
}

/* Add a theme, or put it in the place of the one with its name. */
static void add(struct picker *s, const char *name, const sw_theme *theme,
                const char *file) {
    struct theme *t = find(s, name);
    if (!t) {
        s->themes = realloc(s->themes, (size_t)(s->count + 1) * sizeof *t);
        if (!s->themes)
            abort();
        t = &s->themes[s->count++];
        *t = (struct theme){ 0 };
        snprintf(t->name, sizeof t->name, "%s", name);
    }
    t->theme = *theme;
    free(t->file);
    t->file = file ? strdup(file) : NULL;
}

static bool good_name(const char *name) {
    for (const char *p = name; *p; p++)
        if (*p == '/' || iscntrl((unsigned char)*p))
            return false;
    return *name && *name != '.' &&
           strlen(name) < sizeof((struct theme *)0)->name;
}

static int by_name(const void *a, const void *b) {
    return strcasecmp(((const struct theme *)a)->name,
                      ((const struct theme *)b)->name);
}

static void load_themes(struct picker *s) {
    const char *name;
    for (int i = 0; (name = sw_theme_at(i)); i++)
        add(s, name, sw_theme_find(name), NULL);

    char base[PATH_MAX], folder[PATH_MAX], file[PATH_MAX];
    DIR *dir = xdg_dir(base, "XDG_CONFIG_HOME", ".config") &&
                       join(folder, "%s/swan/themes", base)
                   ? opendir(folder)
                   : NULL;
    struct dirent *entry;
    while (dir && (entry = readdir(dir))) {
        sw_theme theme;
        if (good_name(entry->d_name) &&
            join(file, "%s/%s/colors.toml", folder, entry->d_name) &&
            access(file, F_OK) == 0 && sw_theme_load(&theme, file))
            add(s, entry->d_name, &theme, file);
    }
    if (dir)
        closedir(dir);
    qsort(s->themes, (size_t)s->count, sizeof *s->themes, by_name);
    /* Only now do the names stay where they are. */
    for (int i = 0; i < s->count; i++)
        s->themes[i].theme.name = s->themes[i].name;
}

/* The theme called name, or as Omarchy has it, "Tokyo Night" for tokyo-night.
 */
static struct theme *find_loosely(struct picker *s, const char *name) {
    char slug[64];
    size_t i = 0;
    struct theme *t = find(s, name);
    for (; name[i] && i < sizeof slug - 1; i++)
        slug[i] = name[i] == ' ' ? '-' : (char)tolower((unsigned char)name[i]);
    slug[i] = 0;
    return t || name[i] ? t : find(s, slug);
}

/* Using one. */

/* Exchange two folders, so that there is always one at theme. If there was none
 * yet, next moves there. */
static bool swap(const char *next, const char *theme, const char *spare) {
    if (renameat2(AT_FDCWD, next, AT_FDCWD, theme, RENAME_EXCHANGE) == 0)
        return true;
    if (errno == ENOENT)
        return rename(next, theme) == 0;
    if (errno != EINVAL && errno != ENOSYS && errno != EOPNOTSUPP)
        return false;
    /* This file system can't, so theme is gone for a moment. */
    if (!remove_dir(spare))
        return false;
    if (rename(theme, spare) != 0)
        return errno == ENOENT && rename(next, theme) == 0;
    if (rename(next, theme) != 0) {
        int error = errno;
        rename(spare, theme);
        errno = error;
        return false;
    }
    return rename(spare, next) == 0;
}

/* Make t the theme that apps follow. All of it is prepared and checked beside
 * the one in use, which stays if anything goes wrong. */
static bool use(const struct theme *t, char *error, size_t size) {
    char base[PATH_MAX], current[PATH_MAX], lock_file[PATH_MAX];
    char next[PATH_MAX], theme[PATH_MAX], spare[PATH_MAX];
    char colors[PATH_MAX], name[PATH_MAX], next_name[PATH_MAX];

    if (!xdg_dir(base, "XDG_STATE_HOME", ".local/state") ||
        !join(current, "%s/swan/current", base) ||
        !join(lock_file, "%s/swan/theme.lock", base) ||
        !join(theme, "%s/theme", current) ||
        !join(next, "%s/next-theme", current) ||
        !join(spare, "%s/old-theme", current) ||
        !join(colors, "%s/colors.toml", next) ||
        !join(name, "%s/theme.name", current) ||
        !join(next_name, "%s/theme.name.new", current)) {
        snprintf(error, size, "there is no home folder to keep it in");
        return false;
    }
    if (!make_dirs(current)) {
        snprintf(error, size, "can't make %s: %s", current, strerror(errno));
        return false;
    }
    int lock = open(lock_file, O_RDWR | O_CREAT | O_CLOEXEC, 0644);
    if (lock < 0 || flock(lock, LOCK_EX) != 0) {
        snprintf(error, size, "can't lock %s: %s", lock_file, strerror(errno));
        if (lock >= 0)
            close(lock);
        return false;
    }

    sw_theme check;
    bool ok = remove_dir(next) && mkdir(next, 0755) == 0 &&
              (t->file ? copy_file(t->file, colors)
                       : sw_theme_save(&t->theme, colors)) &&
              write_name(next_name, t->name);
    if (ok && !sw_theme_load(&check, colors)) {
        ok = false;
        errno = EINVAL;
    }
    bool had = access(theme, F_OK) == 0;
    ok = ok && swap(next, theme, spare);
    if (ok && rename(next_name, name) != 0) {
        int problem = errno;
        if (had)
            swap(next, theme, spare);
        else
            rename(theme, next);
        errno = problem;
        ok = false;
    }
    if (!ok)
        snprintf(error, size, "can't use %s: %s", t->name, strerror(errno));
    /* What was prepared, or the theme before this one. */
    remove_dir(next);
    unlink(next_name);
    close(lock);
    return ok;
}

/* The window. */

static bool matches(const char *name, const char *query) {
    for (; *name; name++) {
        int i = 0;
        while (query[i] && (tolower((unsigned char)query[i]) ==
                                tolower((unsigned char)name[i]) ||
                            (query[i] == ' ' && name[i] == '-')))
            i++;
        if (!query[i])
            return true;
    }
    return !*query;
}

static void apply(struct picker *s) {
    if (s->selected < 0)
        return;
    s->error[0] = 0;
    use(&s->themes[s->selected], s->error, sizeof s->error);
    s->chosen = find_current(s->current);
}

/* A theme in its own colours. */
static void card(sw_ui *ui, const struct theme *t, bool selected, bool current,
                 sw_pointer *p) {
    static const sw_color swatches[] = { SW_PRIMARY, SW_SECONDARY, SW_ACCENT,
                                         SW_SUCCESS, SW_WARNING,   SW_ERROR };
    const uint32_t *c = t->theme.colors;
    sw_rect r = sw_space(ui, 150, 68, sw_s.w_full, sw_s.pointer(p),
                         sw_s.scroll_into_view(selected));
    uint32_t edge = selected || p->over ? sw_argb(ui, sw_c.primary)
                                        : sw_argb(ui, sw_c.base_300);
    int line = selected ? 3 : 1;
    sw_fill_argb(ui, r, 8, edge);
    sw_fill_argb(ui, (sw_rect){ line, line, r.w - 2 * line, r.h - 2 * line },
                 8 - line, c[SW_BASE_100]);
    sw_rect title = { 12, 8, r.w - 44, 24 };
    sw_text_in_argb(ui, title, t->name, c[SW_BASE_CONTENT]);
    if (current)
        sw_path_argb(ui, (sw_rect){ r.w - 30, 11, 18, 18 }, swc_icon_check, 24,
                     2, c[SW_BASE_CONTENT]);
    for (int i = 0; i < 6; i++)
        sw_fill_argb(ui, (sw_rect){ 12 + 20 * i, 40, 15, 15 }, 8,
                     c[swatches[i]]);
    sw_space_end(ui);
}

/* Ordinary controls, since the window is in the selected theme. */
static void preview(sw_ui *ui, struct picker *s) {
    static const char *const tabs[] = { "Day", "Week", "Month" };

    sw_div(ui, sw_s.flex_row, sw_s.items.center) {
        swc_icon(ui, swc_icon_palette, sw_s.text.primary);
        sw_label(ui, sw_theme_name(ui), sw_s.text.lg, sw_s.font.bold,
                 sw_s.truncate);
    }
    sw_label(ui, "Muted text on a panel", sw_s.text.muted);
    sw_div(ui, sw_s.flex_row) {
        sw_btn(ui, "Primary", sw_s.primary, sw_s.sm);
        sw_btn(ui, "Accent", sw_s.accent, sw_s.sm);
        sw_btn(ui, "Plain", sw_s.sm);
    }
    sw_div(ui, sw_s.flex_row) {
        sw_btn(ui, "Outline", sw_s.outline, sw_s.sm);
        sw_btn(ui, "Error", sw_s.error, sw_s.sm);
        sw_btn(ui, "Ghost", sw_s.ghost, sw_s.sm);
    }
    swc_tabs(ui, tabs, 3, &s->tab);
    sw_input(ui, s->text, sizeof s->text, sw_s.w_full);
    sw_range(ui, &s->volume, sw_s.w_full);
    sw_progress(ui, s->volume, sw_s.w_full, sw_s.bg.secondary);
    swc_toggle(ui, "Wi-Fi", &s->wifi, sw_s.success);
    sw_checkbox(ui, "Start at login", &s->start);
    sw_div(ui, sw_s.flex_row) {
        sw_radio(ui, "Small", &s->size, 0);
        sw_radio(ui, "Large", &s->size, 1);
    }
    sw_div(ui, sw_s.flex_row) {
        swc_badge(ui, "Info", sw_s.info);
        swc_badge(ui, "Success", sw_s.success);
        swc_badge(ui, "Warning", sw_s.warning);
    }
    swc_alert(ui, "Saved", sw_s.success);
}

/* Any letter or number starts a search. */
static bool search_key(sw_ui *ui, char *query) {
    for (const char *k = "abcdefghijklmnopqrstuvwxyz0123456789"; *k; k++) {
        if (sw_shortcut(ui, (char[]){ *k, 0 })) {
            memcpy(query, (char[]){ *k, 0 }, 2);
            return true;
        }
    }
    return false;
}

static void draw(sw_ui *ui, void *data) {
    struct picker *s = data;
    int width = sw_window_rect(ui).w;
    bool wide = width >= 640;
    int columns = (width - (wide ? 320 : 16)) / 170;
    columns = columns < 1 ? 1 : columns;

    bool submitted;
    sw_div(ui, sw_s.flex_row, sw_s.items.center) {
        swc_icon(ui, swc_icon_search, sw_s.text.muted);
        bool typed = search_key(ui, s->query);
        sw_input(ui, s->query, sizeof s->query, sw_s.flex_1);
        if (typed) {
            sw_input_focus(ui);
            sw_input_select(ui, 1, 1);
        }
        submitted = sw_input_submitted(ui);
        if (sw_btn(ui, "Apply", sw_s.primary, sw_s.disabled(s->selected < 0)))
            apply(s);
    }

    /* The themes that match, and the place of the selected one in them. */
    int shown[s->count], count = 0, at = -1;
    for (int i = 0; i < s->count; i++) {
        if (!matches(s->themes[i].name, s->query))
            continue;
        if (i == s->selected)
            at = count;
        shown[count++] = i;
    }
    if (strcmp(s->query, s->filtered) != 0) {
        strcpy(s->filtered, s->query);
        if (at < 0 && count)
            at = 0;
    }
    int move = sw_shortcut(ui, "right") - sw_shortcut(ui, "left") +
               columns * (sw_shortcut(ui, "down") - sw_shortcut(ui, "up"));
    if (move && count) {
        int to = at < 0 ? 0 : at + move;
        if (to >= 0 && to < count)
            at = to;
    }
    if (sw_shortcut(ui, "home") && count)
        at = 0;
    if (sw_shortcut(ui, "end"))
        at = count - 1;
    if (at >= 0)
        s->selected = shown[at];
    if ((sw_shortcut(ui, "enter") || submitted) && at >= 0)
        apply(s);

    sw_div(ui, sw_s.flex_row, sw_s.flex_1) {
        sw_div(ui, sw_s.grid_cols(columns), sw_s.flex_1, sw_s.h_full,
               sw_s.overflow_y_auto) {
            for (int i = 0; i < count; i++) {
                const struct theme *t = &s->themes[shown[i]];
                sw_key(ui, (uint64_t)shown[i]) {
                    sw_pointer p;
                    bool current = s->chosen && !strcmp(t->name, s->current);
                    card(ui, t, shown[i] == s->selected, current, &p);
                    if (p.clicked)
                        s->selected = shown[i];
                    if (p.double_clicked)
                        apply(s);
                }
            }
            if (!count)
                sw_label(ui, "No themes match", sw_s.text.muted);
        }
        if (wide) {
            sw_div(ui, sw_s.w_px(296), sw_s.p(4), sw_s.h_full, sw_s.bg.base_200,
                   sw_s.rounded.lg, sw_s.overflow_y_auto) {
                preview(ui, s);
            }
        }
    }

    if (s->error[0]) {
        swc_alert(ui, s->error, sw_s.error);
    } else {
        char status[128];
        snprintf(status, sizeof status,
                 s->chosen ? "In use: %s"
                           : "In use: %s, as none was chosen here",
                 s->current);
        sw_div(ui, sw_s.flex_row) {
            sw_label(ui, status, sw_s.text.muted, sw_s.truncate);
            sw_spacer(ui);
            if (wide)
                sw_label(ui, "Arrows look, Enter applies, type to search",
                         sw_s.text.muted, sw_s.truncate);
        }
    }
    /* Look at it in this window; other apps wait for Apply. */
    if (s->selected >= 0)
        sw_set_custom_theme(ui, &s->themes[s->selected].theme);
}

/* It may be changed by another program. */
static bool look_again(sw_io *io, void *data) {
    (void)io;
    struct picker *s = data;
    char name[64];
    bool chosen = find_current(name);
    if (chosen == s->chosen && strcmp(name, s->current) == 0)
        return false;
    s->chosen = chosen;
    strcpy(s->current, name);
    return true;
}

static void start(sw_io *io, void *data) {
    (void)data;
    sw_every(io, 1000, look_again);
}

static const char usage[] =
    "Usage: swan-themes [list | current | set THEME]\n"
    "\n"
    "Choose the theme of every Swan app that doesn't have one of its own.\n"
    "Without arguments, it opens a window to pick one in.\n"
    "\n"
    "  list       print the names of the themes\n"
    "  current    print the name of the one in use\n"
    "  set THEME  use this one\n"
    "\n"
    "Add themes in ~/.config/swan/themes/NAME/colors.toml, as for Omarchy.\n";

static int command(struct picker *s, int argc, char **argv) {
    if (argc == 2 && strcmp(argv[1], "list") == 0) {
        load_themes(s);
        for (int i = 0; i < s->count; i++)
            puts(s->themes[i].name);
        return 0;
    }
    if (argc == 2 && strcmp(argv[1], "current") == 0) {
        find_current(s->current);
        puts(s->current);
        return 0;
    }
    if (argc == 3 && strcmp(argv[1], "set") == 0) {
        load_themes(s);
        struct theme *t = find_loosely(s, argv[2]);
        if (!t) {
            fprintf(stderr,
                    "swan-themes: there is no theme called \"%s\"; see "
                    "swan-themes list\n",
                    argv[2]);
            return 1;
        }
        if (!use(t, s->error, sizeof s->error)) {
            fprintf(stderr, "swan-themes: %s\n", s->error);
            return 1;
        }
        return 0;
    }
    bool help = argc == 2 &&
                (strcmp(argv[1], "--help") == 0 || strcmp(argv[1], "-h") == 0 ||
                 strcmp(argv[1], "help") == 0);
    fputs(usage, help ? stdout : stderr);
    return help ? 0 : 2;
}

int main(int argc, char **argv) {
    struct picker state = {
        .selected = -1,
        .volume = 60,
        .wifi = true,
        .text = "Some text",
    };
    int status;
    if (argc > 1) {
        status = command(&state, argc, argv);
    } else {
        load_themes(&state);
        state.chosen = find_current(state.current);
        struct theme *t = state.chosen ? find(&state, state.current) : NULL;
        if (t)
            state.selected = (int)(t - state.themes);
        status = sw_run(&(sw_app){ .name = "swan-themes",
                                   .width = 880,
                                   .height = 600,
                                   .draw = draw,
                                   .state = &state,
                                   .start = start });
    }
    for (int i = 0; i < state.count; i++)
        free(state.themes[i].file);
    free(state.themes);
    return status;
}
