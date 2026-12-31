/* Choose the theme of every Swan app that doesn't have one of its own.
 *
 *     swan-themes               pick one in a window
 *     swan-themes list          the names, one on each line
 *     swan-themes current       the one in use
 *     swan-themes set nord      use this one
 *     swan-themes dark          the dark theme, or light, or toggle
 *     swan-themes mode          print light or dark
 *     swan-themes unset         none of these: follow the desktop's again
 *
 * They are Swan's own themes, and those in ~/.config/swan/themes: a folder
 * each, with an Omarchy colors.toml in it. As Omarchy does, this puts the
 * theme in ~/.local/state/swan/current/theme, where running apps notice it.
 *
 * Other apps follow the desktop's color-scheme, so using a light or a dark
 * theme sets that to match. The last one used of each kind is kept in
 * ~/.config/swan/theme-pair.toml, and dark, light and toggle go between the
 * two.
 *
 * On a desktop with Omarchy, swan apps follow its theme until one is set here,
 * and the settings of the other apps are left to it.
 *
 * It has to work everywhere, so it can do without its shader.
 * swan-shaders: optional */
#define _GNU_SOURCE
#include "swan-icons.h"
#include "swan.h"
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <ftw.h>
#include <limits.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

enum { LIGHT, DARK };
static const char *const mode_names[] = { "light", "dark" };

struct theme {
    char name[64];
    int mode;   /* LIGHT or DARK */
    char *file; /* its colors.toml, or NULL if it is built in */
    sw_theme theme;
};

/* For the shader. */
struct stone {
    float age; /* seconds since it fell */
};

struct picker {
    struct theme *themes;
    int count;
    int selected; /* shown in this window, or -1 */
    char current[64];
    bool chosen;      /* current is from here, and not from Omarchy */
    int current_mode; /* whether it is a light theme */
    int mode;         /* whether the desktop is light */
    char pair[2][64]; /* the names in theme-pair.toml, or "" */
    char message[PATH_MAX + 256];
    bool failed;    /* the message is an error, and not a warning */
    bool took_over; /* or only says that apps stop following Omarchy */
    bool omarchy;   /* it is on this desktop */
    char query[64], filtered[64]; /* and what is filtered already */

    /* For the preview's controls. */
    int volume, size, tab;
    bool wifi, start;
    char text[32];
    int rippled; /* the theme that the ripple is for */
    struct stone stone;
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

/* Which theme apps follow now, and the folder it is in, or "" if there is none.
 * Returns whether it was chosen here. */
static bool find_current(char name[64], char folder[PATH_MAX]) {
    char base[PATH_MAX];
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
    *folder = 0;
    return false;
}

/* Whether Omarchy is there. Other apps' settings are up to it then. */
static bool has_omarchy(void) {
    char folder[PATH_MAX];
    const char *home = getenv("HOME");
    return home && ((join(folder, "%s/.local/state/omarchy/current", home) &&
                     access(folder, F_OK) == 0) ||
                    (join(folder, "%s/.config/omarchy/current", home) &&
                     access(folder, F_OK) == 0));
}

static bool follows_omarchy(void) {
    char name[64], folder[PATH_MAX];
    return has_omarchy() && !find_current(name, folder);
}

/* The themes there are. */

/* A theme is light if its text is darker than its background. */
static int mode_of(const sw_theme *theme) {
    static const int weights[] = { 2126, 7152, 722 };
    long light = 0;
    for (int i = 0; i < 3; i++) {
        long text = theme->colors[SW_BASE_CONTENT] >> (16 - 8 * i) & 0xff;
        long back = theme->colors[SW_BASE_100] >> (16 - 8 * i) & 0xff;
        light += weights[i] * (back * back - text * text);
    }
    return light > 0 ? LIGHT : DARK;
}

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
    for (int i = 0; i < s->count; i++) {
        s->themes[i].theme.name = s->themes[i].name;
        s->themes[i].mode = mode_of(&s->themes[i].theme);
    }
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

/* The pair: the light and the dark theme. */

/* The text in quotes at s, or false if that isn't all there is. */
static bool parse_name(const char *s, char name[64]) {
    char quote = *s++, text[64];
    size_t n = 0;
    if (quote != '"' && quote != '\'')
        return false;
    for (; *s && *s != quote; s++) {
        if (quote == '"' && *s == '\\' && *++s != '"' && *s != '\\')
            return false;
        if (n == 63)
            return false;
        text[n++] = *s;
    }
    if (!*s)
        return false;
    s += 1 + strspn(s + 1, " \t\r\n");
    if (*s && *s != '#')
        return false;
    text[n] = 0;
    strcpy(name, text);
    return true;
}

/* Read theme-pair.toml. What it doesn't have is "". Returns 0, or the first
 * line that can't be read, or -1 if none of it can. */
static int read_pair(char pair[2][64]) {
    char base[PATH_MAX], path[PATH_MAX], text[512];
    pair[LIGHT][0] = pair[DARK][0] = 0;
    if (!xdg_dir(base, "XDG_CONFIG_HOME", ".config") ||
        !join(path, "%s/swan/theme-pair.toml", base))
        return 0;
    FILE *f = fopen(path, "r");
    if (!f)
        return errno == ENOENT || errno == ENOTDIR ? 0 : -1;
    int bad = 0;
    for (int line = 1; fgets(text, sizeof text, f); line++) {
        const char *key = text + strspn(text, " \t\r\n");
        size_t len = strcspn(key, " \t=");
        const char *value = key + len + strspn(key + len, " \t");
        if (!*key || *key == '#')
            continue;
        bool ok = *value == '=';
        if (ok) {
            value += 1 + strspn(value + 1, " \t");
            if (len == 5 && !strncmp(key, "light", 5))
                ok = parse_name(value, pair[LIGHT]);
            else if (len == 4 && !strncmp(key, "dark", 4))
                ok = parse_name(value, pair[DARK]);
        }
        if (!ok && !bad)
            bad = line;
    }
    if (ferror(f))
        bad = -1;
    fclose(f);
    return bad;
}

/* Say what in theme-pair.toml counts for nothing. */
static void check_pair(struct picker *s, int bad) {
    if (bad > 0)
        fprintf(stderr, "swan-themes: theme-pair.toml: can't read line %d\n",
                bad);
    else if (bad)
        fprintf(stderr, "swan-themes: can't read theme-pair.toml\n");
    for (int mode = LIGHT; mode <= DARK; mode++) {
        const char *name = s->pair[mode];
        struct theme *t = find(s, name);
        if (*name && !t)
            fprintf(stderr,
                    "swan-themes: theme-pair.toml: there is no theme called "
                    "\"%s\"\n",
                    name);
        else if (t && t->mode != mode)
            fprintf(stderr, "swan-themes: theme-pair.toml: %s isn't %s\n", name,
                    mode_names[mode]);
    }
}

static bool write_pair(char pair[2][64], char path[PATH_MAX]) {
    char base[PATH_MAX], next[PATH_MAX], target[PATH_MAX];
    if (!xdg_dir(base, "XDG_CONFIG_HOME", ".config") ||
        !join(path, "%s/swan", base) || !make_dirs(path) ||
        !join(path, "%s/swan/theme-pair.toml", base))
        return false;
    /* With someone's dotfiles it may be a link, which stays one. */
    if (!realpath(path, target))
        strcpy(target, path);
    if (!join(next, "%s.new", target))
        return false;
    FILE *f = fopen(next, "w");
    if (!f)
        return false;
    for (int mode = LIGHT; mode <= DARK; mode++) {
        if (!pair[mode][0])
            continue;
        fprintf(f, "%s = \"", mode_names[mode]);
        for (const char *p = pair[mode]; *p; p++)
            fprintf(f, *p == '"' || *p == '\\' ? "\\%c" : "%c", *p);
        fputs("\"\n", f);
    }
    bool ok = !ferror(f);
    ok = fclose(f) == 0 && ok && rename(next, target) == 0;
    if (!ok) {
        int problem = errno;
        unlink(next);
        errno = problem;
    }
    return ok;
}

/* The light or the dark theme: the one chosen, or else the one that goes with
 * the other, or else swan's own. */
static struct theme *pair_theme(struct picker *s, int mode) {
    static const char *const families[][2] = {
        { "gruvbox-light", "gruvbox" },    { "latte", "catppuccin" },
        { "rose-pine-dawn", "rose-pine" }, { "flexoki-light", "flexoki" },
        { "github-light", "github-dark" },
    };
    struct theme *t = find(s, s->pair[mode]);
    if (t && t->mode == mode)
        return t;
    struct theme *other = find(s, s->pair[!mode]);
    if (!other || other->mode == mode)
        other = find_loosely(s, s->current);
    if (other && other->mode == mode)
        return other;
    for (size_t i = 0; other && i < sizeof families / sizeof *families; i++) {
        t = find(s, families[i][mode]);
        if (strcmp(other->name, families[i][!mode]) == 0 && t->mode == mode)
            return t;
    }
    return find(s, mode_names[mode]);
}

/* The desktop's settings, which other apps follow. */

/* Run a program and read what it prints. False if it can't be run, fails, or
 * takes more than a few seconds. */
static bool run(char *const argv[], char *out, size_t size) {
    extern char **environ;
    posix_spawn_file_actions_t files;
    int ends[2], status, error;
    size_t len = 0;
    pid_t pid;

    if (pipe2(ends, O_CLOEXEC) != 0)
        return false;
    posix_spawn_file_actions_init(&files);
    posix_spawn_file_actions_addopen(&files, 0, "/dev/null", O_RDONLY, 0);
    posix_spawn_file_actions_adddup2(&files, ends[1], 1);
    posix_spawn_file_actions_addopen(&files, 2, "/dev/null", O_WRONLY, 0);
    error = posix_spawnp(&pid, argv[0], &files, NULL, argv, environ);
    posix_spawn_file_actions_destroy(&files);
    close(ends[1]);
    if (error) {
        close(ends[0]);
        errno = error;
        return false;
    }
    /* Its output ends when it does. */
    ssize_t n = 0;
    while (len < size - 1) {
        struct pollfd ready = { .fd = ends[0], .events = POLLIN };
        if (poll(&ready, 1, 5000) <= 0) {
            kill(pid, SIGKILL);
            break;
        }
        n = read(ends[0], out + len, size - 1 - len);
        if (n <= 0)
            break;
        len += (size_t)n;
    }
    out[len] = 0;
    close(ends[0]);
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {
    }
    errno = EIO;
    return WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

static bool get_setting(char *key, char value[64]) {
    char *argv[] = { "gsettings", "get", "org.gnome.desktop.interface", key,
                     NULL };
    char out[64];
    *value = 0;
    if (!run(argv, out, sizeof out))
        return false;
    /* It is printed in quotes. */
    if (*out == '\'')
        sscanf(out, "'%63[^'\n]", value);
    return *value;
}

/* It is read back, as without a place to keep it gsettings only seems to work.
 */
static bool change_setting(char *key, char *value) {
    char *argv[] = { "gsettings", "set", "org.gnome.desktop.interface",
                     key,         value, NULL };
    char now[64];
    if (!get_setting(key, now))
        return false;
    if (strcmp(now, value) == 0)
        return true;
    return run(argv, now, sizeof now) && get_setting(key, now) &&
           strcmp(now, value) == 0;
}

/* Make the other apps light or dark. */
static bool change_others(int mode) {
    char gtk[64];
    if (!change_setting("color-scheme",
                        mode == DARK ? "prefer-dark" : "prefer-light"))
        return false;
    /* For old GTK apps, unless it is someone else's theme. */
    if (get_setting("gtk-theme", gtk) &&
        (!strcmp(gtk, "Adwaita") || !strcmp(gtk, "Adwaita-dark")))
        change_setting("gtk-theme", mode == DARK ? "Adwaita-dark" : "Adwaita");
    return true;
}

/* Find out what is in use now. Returns what read_pair does. */
static int look(struct picker *s) {
    char folder[PATH_MAX], file[PATH_MAX], scheme[64];
    sw_theme theme;
    s->chosen = find_current(s->current, folder);
    s->current_mode = DARK;
    if (*folder && join(file, "%s/theme/colors.toml", folder) &&
        sw_theme_load(&theme, file))
        s->current_mode = mode_of(&theme);
    s->omarchy = has_omarchy();
    s->mode = s->current_mode;
    if (!s->omarchy && get_setting("color-scheme", scheme))
        s->mode = strcmp(scheme, "prefer-dark") == 0 ? DARK : LIGHT;
    return read_pair(s->pair);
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

/* Hold this while changing the theme, the pair and the setting, so that they
 * agree. Returns what to close, or -1. */
static int lock_themes(char *error, size_t size) {
    char base[PATH_MAX], folder[PATH_MAX], file[PATH_MAX];
    if (!xdg_dir(base, "XDG_STATE_HOME", ".local/state") ||
        !join(folder, "%s/swan", base) ||
        !join(file, "%s/theme.lock", folder)) {
        snprintf(error, size, "there is no home folder to keep it in");
        return -1;
    }
    if (!make_dirs(folder)) {
        snprintf(error, size, "can't make %s: %s", folder, strerror(errno));
        return -1;
    }
    int lock = open(file, O_RDWR | O_CREAT | O_CLOEXEC, 0644);
    if (lock < 0 || flock(lock, LOCK_EX) != 0) {
        snprintf(error, size, "can't lock %s: %s", file, strerror(errno));
        if (lock >= 0)
            close(lock);
        return -1;
    }
    return lock;
}

/* Make t the theme that apps follow. All of it is prepared and checked beside
 * the one in use, which stays if anything goes wrong. */
static bool use(const struct theme *t, char *error, size_t size) {
    char base[PATH_MAX], current[PATH_MAX];
    char next[PATH_MAX], theme[PATH_MAX], spare[PATH_MAX];
    char colors[PATH_MAX], name[PATH_MAX], next_name[PATH_MAX];

    if (!xdg_dir(base, "XDG_STATE_HOME", ".local/state") ||
        !join(current, "%s/swan/current", base) ||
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
    return ok;
}

/* What follows changes the theme, and leaves what went wrong in s->message.
 * They return false if the theme stayed; else that is only a warning. */

static void remember(struct picker *s, const struct theme *t) {
    char path[PATH_MAX] = "theme-pair.toml";
    if (strcmp(s->pair[t->mode], t->name) == 0)
        return;
    strcpy(s->pair[t->mode], t->name);
    if (!write_pair(s->pair, path))
        snprintf(s->message, sizeof s->message, "can't write %s: %s", path,
                 strerror(errno));
}

static bool match_others(struct picker *s, int mode) {
    if (has_omarchy() || change_others(mode))
        return true;
    snprintf(s->message, sizeof s->message,
             errno == ENOENT
                 ? "only Swan's theme changed: there is no gsettings to tell "
                   "other apps with"
                 : "only Swan's theme changed: gsettings couldn't change the "
                   "setting for other apps");
    return false;
}

/* Use t, and keep it as the light or the dark one. */
static bool choose(struct picker *s, const struct theme *t) {
    s->message[0] = 0;
    s->took_over = false;
    int lock = lock_themes(s->message, sizeof s->message);
    bool followed = follows_omarchy();
    s->failed = lock < 0 || !use(t, s->message, sizeof s->message);
    if (!s->failed) {
        if (read_pair(s->pair))
            fprintf(stderr, "swan-themes: writing theme-pair.toml again, as "
                            "it couldn't be read\n");
        remember(s, t);
        match_others(s, t->mode);
        if (followed && !s->message[0]) {
            s->took_over = true;
            snprintf(s->message, sizeof s->message,
                     "Swan apps no longer follow Omarchy's theme. To go back: "
                     "swan-themes unset");
        }
    }
    if (lock >= 0)
        close(lock);
    return !s->failed;
}

enum { TOGGLE = -1 };

/* Omarchy's theme stays until one of swan's is set. */
static bool leave_to_omarchy(struct picker *s) {
    if (!follows_omarchy())
        return false;
    s->failed = true;
    snprintf(s->message, sizeof s->message,
             "Swan apps follow Omarchy's theme, so switch it there. To choose "
             "Swan's own: swan-themes set NAME");
    return true;
}

/* Use the light or the dark theme, or the other one. */
static bool switch_mode(struct picker *s, int mode) {
    s->message[0] = 0;
    s->took_over = false;
    /* Before the lock too, which is a file. */
    if (leave_to_omarchy(s))
        return false;
    int lock = lock_themes(s->message, sizeof s->message);
    s->failed = lock < 0;
    if (s->failed)
        return false;
    if (leave_to_omarchy(s)) {
        close(lock);
        return false;
    }

    int bad = look(s);
    check_pair(s, bad);
    int to = mode == TOGGLE ? !s->mode : mode;
    s->failed = !use(pair_theme(s, to), s->message, sizeof s->message);
    if (!s->failed) {
        /* One chosen before there were pairs, or it couldn't come back. */
        const struct theme *old = s->chosen ? find(s, s->current) : NULL;
        if (old && !bad && !s->pair[LIGHT][0] && !s->pair[DARK][0])
            remember(s, old);
        /* While the setting can't change, that is the theme already in use.
         * The other one is what the setting says. */
        if (!match_others(s, to) && mode == TOGGLE && s->current_mode == to) {
            s->message[0] = 0;
            s->failed = !use(pair_theme(s, !to), s->message, sizeof s->message);
        }
    }
    close(lock);
    return !s->failed;
}

/* Remove a folder with a theme that use put there, or a link to one. */
static bool remove_theme(const char *current, const char *name) {
    char folder[PATH_MAX], colors[PATH_MAX];
    if (!join(folder, "%s/%s", current, name) ||
        !join(colors, "%s/colors.toml", folder))
        return false;
    if (unlink(folder) == 0) /* only a link goes that way */
        return true;
    if (unlink(colors) != 0 && errno != ENOENT && errno != ENOTDIR)
        return false;
    /* Anything else in it is someone's, and stays. */
    rmdir(folder);
    return true;
}

/* Give up the theme chosen here, so that apps follow the desktop's again. The
 * pair is kept for the next time. */
static bool unset(struct picker *s) {
    char base[PATH_MAX], current[PATH_MAX], name[PATH_MAX];
    struct stat st;
    s->message[0] = 0;
    s->failed = s->took_over = false;
    if (!xdg_dir(base, "XDG_STATE_HOME", ".local/state") ||
        !join(current, "%s/swan/current", base) ||
        !join(name, "%s/theme.name", current) || lstat(current, &st) != 0)
        return true;
    int lock = lock_themes(s->message, sizeof s->message);
    s->failed = lock < 0;
    if (s->failed)
        return false;
    bool ok;
    if (lstat(current, &st) == 0 && S_ISLNK(st.st_mode))
        /* What it leads to, perhaps Omarchy's own, isn't from here. */
        ok = unlink(current) == 0;
    else
        ok = remove_theme(current, "theme") &&
             remove_theme(current, "next-theme") &&
             remove_theme(current, "old-theme") &&
             (unlink(name) == 0 || errno == ENOENT);
    if (ok) {
        rmdir(current);
    } else {
        s->failed = true;
        snprintf(s->message, sizeof s->message,
                 "can't remove the theme in %s: %s", current, strerror(errno));
    }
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
    choose(s, &s->themes[s->selected]);
    look(s);
}

/* Show the theme in use in this window. */
static void select_current(struct picker *s) {
    struct theme *t = s->chosen ? find(s, s->current) : NULL;
    if (t)
        s->selected = (int)(t - s->themes);
}

/* A theme in its own colours. */
static void card(sw_ui *ui, const struct theme *t, bool selected, bool current,
                 bool paired, sw_pointer *p) {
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
        sw_path_argb(ui, (sw_rect){ r.w - 30, 11, 18, 18 }, sw_icon_check, 24,
                     2, c[SW_BASE_CONTENT]);
    if (paired)
        sw_path_argb(ui, (sw_rect){ r.w - 30, 39, 18, 18 },
                     t->mode == DARK ? sw_icon_moon : sw_icon_sun, 24, 2,
                     c[SW_BASE_CONTENT]);
    for (int i = 0; i < 6; i++)
        sw_fill_argb(ui, (sw_rect){ 12 + 20 * i, 40, 15, 15 }, 8,
                     c[swatches[i]]);
    sw_space_end(ui);
}

/* The light or the dark theme that was chosen, by name. */
static void choice(sw_ui *ui, const char *mode, const char *icon,
                   const char *name, bool in_use) {
    char text[128];
    snprintf(text, sizeof text, "%s: %s%s", mode, name,
             in_use ? ", in use" : "");
    sw_div(ui, sw_s.flex_row, sw_s.items.center) {
        sw_icon(ui, icon, sw_s.sm);
        if (in_use)
            sw_label(ui, text, sw_s.font.bold, sw_s.truncate);
        else
            sw_label(ui, text, sw_s.truncate);
    }
}

/* A stone falls in a pond of the theme's main colours. The name is on the left,
 * where the pond stays close to primary. */
// clang-format off
SW_SHADER(pond,
    float4 main(SwanFragment f, stone s) {
        float d = distance(f.at, float2(0.62 * f.size.x / f.size.y, 0.15));
        float edge = d - 2.6 * s.age;
        float wave = sin(13.0 * edge) * exp(-1.6 * abs(edge) - 1.1 * s.age) +
                     sin(13.0 * d) * 0.16 * exp(-0.7 * d);
        float3 c = mixOKLab(f.theme.primary, f.theme.secondary, 0.75 * smoothstep(0.35, 1.0, f.uv.x));
        c = mixOKLab(c, f.theme.accent, saturate(1.3 * wave));
        return float4(darken(c, 0.16 * saturate(-wave)), 1);
    }
);
// clang-format on

/* How shaders look in the theme. Without them it is plain primary. */
static void banner(sw_ui *ui, const struct stone *stone) {
    sw_div(ui, sw_s.h(24), sw_s.p(3), sw_s.bg.primary, sw_s.rounded.lg) {
        sw_shader(ui, pond, stone, sw_s.absolute, sw_s.inset(0),
                  sw_s.rounded.lg);
        sw_spacer(ui);
        sw_div(ui, sw_s.flex_row, sw_s.items.center) {
            sw_icon(ui, sw_icon_palette);
            sw_label(ui, sw_theme_name(ui), sw_s.text.lg, sw_s.font.bold,
                     sw_s.truncate);
        }
    }
}

/* Ordinary controls, since the window is in the selected theme. */
static void preview(sw_ui *ui, struct picker *s) {
    static const char *const tabs[] = { "Day", "Week", "Month" };

    banner(ui, &s->stone);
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
    sw_tabs(ui, tabs, 3, &s->tab);
    sw_input(ui, s->text, sizeof s->text, sw_s.w_full);
    sw_range(ui, &s->volume, sw_s.w_full);
    sw_progress(ui, s->volume, sw_s.w_full, sw_s.bg.secondary);
    sw_toggle(ui, "Wi-Fi", &s->wifi, sw_s.success);
    sw_checkbox(ui, "Start at login", &s->start);
    sw_div(ui, sw_s.flex_row) {
        sw_radio(ui, "Small", &s->size, 0);
        sw_radio(ui, "Large", &s->size, 1);
    }
    sw_div(ui, sw_s.flex_row) {
        sw_badge(ui, "Info", sw_s.info);
        sw_badge(ui, "Success", sw_s.success);
        sw_badge(ui, "Warning", sw_s.warning);
    }
    sw_alert(ui, "Saved", sw_s.success);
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

static const char *const mode_titles[] = { "Light", "Dark" };

/* Light or dark, for all apps at once. */
static void mode_switch(sw_ui *ui, struct picker *s) {
    int mode = s->mode;
    if (sw_tabs(ui, mode_titles, 2, &mode,
                sw_s.disabled(s->omarchy && !s->chosen))) {
        switch_mode(s, mode);
        look(s);
        select_current(s);
    }
}

static void draw(sw_ui *ui, void *data) {
    struct picker *s = data;
    int width = sw_window_rect(ui).w;
    bool wide = width >= 640, narrow = width < 400;
    int columns = (width - (wide ? 320 : 16)) / 170;
    columns = columns < 1 ? 1 : columns;

    bool submitted;
    sw_div(ui, sw_s.flex_row, sw_s.items.center) {
        sw_icon(ui, sw_icon_search, sw_s.text.muted);
        bool typed = search_key(ui, s->query);
        sw_input(ui, s->query, sizeof s->query, sw_s.flex_1);
        if (typed) {
            sw_input_focus(ui);
            sw_input_select(ui, 1, 1);
        }
        submitted = sw_input_submitted(ui);
        if (!narrow)
            mode_switch(ui, s);
        if (sw_btn(ui, "Apply", sw_s.primary, sw_s.disabled(s->selected < 0)))
            apply(s);
    }

    if (narrow)
        mode_switch(ui, s);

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

    const struct theme *pair[] = { pair_theme(s, LIGHT), pair_theme(s, DARK) };
    sw_div(ui, sw_s.flex_row, sw_s.flex_1) {
        sw_div(ui, sw_s.grid_cols(columns), sw_s.flex_1, sw_s.h_full,
               sw_s.overflow_y_auto) {
            for (int i = 0; i < count; i++) {
                const struct theme *t = &s->themes[shown[i]];
                sw_key(ui, (uint64_t)shown[i]) {
                    sw_pointer p;
                    bool current = s->chosen && !strcmp(t->name, s->current);
                    card(ui, t, shown[i] == s->selected, current,
                         t == pair[t->mode], &p);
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

    if (s->message[0] && s->failed) {
        sw_alert(ui, s->message, sw_s.error);
    } else if (s->took_over && s->message[0]) {
        sw_alert(ui, s->message, sw_s.info);
    } else if (s->message[0]) {
        sw_alert(ui, s->message, sw_s.warning);
    }
    /* Both choices, and which of them is in use. */
    sw_div(ui, wide ? sw_s.flex_row : sw_s.flex_col, sw_s.gap(wide ? 6 : 1)) {
        for (int mode = LIGHT; mode <= DARK; mode++)
            choice(ui, mode_titles[mode],
                   mode == DARK ? sw_icon_moon : sw_icon_sun, pair[mode]->name,
                   s->chosen && !strcmp(pair[mode]->name, s->current));
        if (!s->chosen) {
            char status[128];
            snprintf(status, sizeof status,
                     s->omarchy ? "Following Omarchy: %s"
                                : "In use: %s, as none was chosen here",
                     s->current);
            sw_label(ui, status, sw_s.text.muted, sw_s.truncate);
        } else if (s->omarchy) {
            if (wide)
                sw_spacer(ui);
            if (sw_btn(ui, "Follow Omarchy again", sw_s.sm, sw_s.outline)) {
                unset(s);
                look(s);
                struct theme *t = find_loosely(s, s->current);
                if (t)
                    s->selected = (int)(t - s->themes);
            }
        } else if (wide) {
            sw_spacer(ui);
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
    char name[64], folder[PATH_MAX], pair[2][64];
    bool chosen = find_current(name, folder);
    read_pair(pair);
    if (chosen == s->chosen && strcmp(name, s->current) == 0 &&
        strcmp(pair[LIGHT], s->pair[LIGHT]) == 0 &&
        strcmp(pair[DARK], s->pair[DARK]) == 0)
        return false;
    bool follow =
        s->selected >= 0 && !strcmp(s->themes[s->selected].name, s->current);
    look(s);
    if (follow)
        select_current(s);
    return true;
}

/* Each theme that is looked at gets a stone. Then the pond is still. */
static bool step(void *data) {
    struct picker *s = data;
    if (s->rippled != s->selected) {
        s->rippled = s->selected;
        s->stone.age = 0;
    }
    if (s->stone.age > 4)
        return false;
    s->stone.age += 1.0f / 60;
    return true;
}

static bool settings_changed(sw_io *io, void *data) {
    (void)io;
    struct picker *s = data;
    int before = s->mode;
    look(s);
    return s->mode != before;
}

static void start(sw_io *io, void *data) {
    (void)data;
    char base[PATH_MAX], settings[PATH_MAX];
    sw_io_every(io, 1000, look_again);
    /* Where dconf keeps what gsettings changes. */
    if (xdg_dir(base, "XDG_CONFIG_HOME", ".config") &&
        join(settings, "%s/dconf/user", base))
        sw_io_watch(io, settings, settings_changed);
}

static const char usage[] =
    "Usage: swan-themes [COMMAND]\n"
    "\n"
    "Choose the theme of every Swan app that doesn't have one of its own.\n"
    "Without arguments, it opens a window to pick one in.\n"
    "\n"
    "  list       print the names of the themes\n"
    "  current    print the name of the one in use\n"
    "  set THEME  use this one, and keep it as the light or the dark one\n"
    "  light      use the light theme\n"
    "  dark       use the dark theme\n"
    "  toggle     use the other one\n"
    "  mode       print light or dark\n"
    "  unset      give up the choice, and follow the desktop's theme again\n"
    "\n"
    "Apps that aren't Swan's become light or dark too, through gsettings.\n"
    "With Omarchy, Swan apps follow its theme until you set one, and the "
    "other\n"
    "apps are left to it.\n"
    "\n"
    "Add themes in ~/.config/swan/themes/NAME/colors.toml, as for Omarchy.\n";

/* The end of a command that changes the theme. */
static int report(const struct picker *s, bool ok) {
    if (s->message[0])
        fprintf(stderr, "swan-themes: %s\n", s->message);
    return ok ? 0 : 1;
}

static int command(struct picker *s, int argc, char **argv) {
    if (argc == 2 && strcmp(argv[1], "list") == 0) {
        load_themes(s);
        for (int i = 0; i < s->count; i++)
            puts(s->themes[i].name);
        return 0;
    }
    if (argc == 2 && strcmp(argv[1], "current") == 0) {
        char folder[PATH_MAX];
        find_current(s->current, folder);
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
        return report(s, choose(s, t));
    }
    if (argc == 2 && strcmp(argv[1], "mode") == 0) {
        look(s);
        puts(mode_names[s->mode]);
        return 0;
    }
    if (argc == 2 && strcmp(argv[1], "unset") == 0)
        return report(s, unset(s));
    static const char *const switches[] = { "light", "dark", "toggle" };
    static const int modes[] = { LIGHT, DARK, TOGGLE };
    for (int i = 0; argc == 2 && i < 3; i++) {
        if (strcmp(argv[1], switches[i]) == 0) {
            load_themes(s);
            return report(s, switch_mode(s, modes[i]));
        }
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
        check_pair(&state, look(&state));
        select_current(&state);
        status = sw_run(&(sw_app){ .name = "swan-themes",
                                   .width = 880,
                                   .height = 600,
                                   .draw = draw,
                                   .state = &state,
                                   .start = start,
                                   .step = step });
    }
    for (int i = 0; i < state.count; i++)
        free(state.themes[i].file);
    free(state.themes);
    return status;
}
