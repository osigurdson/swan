#define _GNU_SOURCE
/* Themes from files: reading Omarchy's colors.toml, which theme an app gets,
 * and following the desktop's as it changes. Everything is in the empty folder
 * given as the argument. */
#include "ui.h"
#include <assert.h>
#include <fcntl.h>
#include <poll.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define NORD                                                                   \
    "mode = \"dark\"\n"                                                        \
    "accent = \"#81a1c1\"\n"                                                   \
    "muted = \"#4c566a\"\n"                                                    \
    "background = \"#2e3440\"\n"                                               \
    "lighter_background = \"#3b4252\"\n"                                       \
    "foreground = \"#d8dee9\"\n"                                               \
    "red = \"#bf616a\"\n"                                                      \
    "yellow = \"#ebcb8b\"\n"                                                   \
    "green = \"#a3be8c\"\n"                                                    \
    "cyan = \"#88c0d0\"\n"                                                     \
    "blue = \"#81a1c1\"\n"                                                     \
    "magenta = \"#b48ead\"\n"
#define LATTE                                                                  \
    "mode = \"light\"\n"                                                       \
    "accent = \"#1e66f5\"\n"                                                   \
    "muted = \"#acb0be\"\n"                                                    \
    "background = \"#eff1f5\"\n"                                               \
    "lighter_background = \"#dce0e8\"\n"                                       \
    "foreground = \"#4c4f69\"\n"                                               \
    "red = \"#d20f39\"\n"                                                      \
    "yellow = \"#df8e1d\"\n"                                                   \
    "green = \"#40a02b\"\n"                                                    \
    "cyan = \"#179299\"\n"                                                     \
    "blue = \"#1e66f5\"\n"                                                     \
    "magenta = \"#ea76cb\"\n"
/* As before Omarchy 4. */
#define OLD_NORD                                                               \
    "accent = \"#81a1c1\"\n"                                                   \
    "cursor = \"#d8dee9\"\n"                                                   \
    "foreground = \"#d8dee9\"\n"                                               \
    "background = \"#2e3440\"\n"                                               \
    "selection_background = \"#4c566a\"\n"                                     \
    "color0 = \"#3b4252\"\n"                                                   \
    "color1 = \"#bf616a\"\n"                                                   \
    "color2 = \"#a3be8c\"\n"                                                   \
    "color3 = \"#ebcb8b\"\n"                                                   \
    "color4 = \"#81a1c1\"\n"                                                   \
    "color5 = \"#b48ead\"\n"                                                   \
    "color6 = \"#88c0d0\"\n"                                                   \
    "color7 = \"#e5e9f0\"\n"                                                   \
    "color8 = \"#4c566a\"\n"

static void put(const char *path, const char *text) {
    FILE *f = fopen(path, "w");
    assert(f && fputs(text, f) >= 0 && fclose(f) == 0);
}

static void run(const char *fmt, ...) {
    char command[1024];
    va_list args;
    va_start(args, fmt);
    vsnprintf(command, sizeof command, fmt, args);
    va_end(args);
    assert(system(command) == 0);
}

static bool reads(sw_theme *theme, const char *text) {
    put("palette.toml", text);
    return sw_theme_load(theme, "palette.toml");
}

static void check_contrast(const sw_theme *t) {
    const uint32_t *c = t->colors;
    static const sw_color fills[] = { SW_PRIMARY, SW_SECONDARY, SW_ACCENT,
                                      SW_INFO,    SW_SUCCESS,   SW_WARNING,
                                      SW_ERROR };
    for (int i = 0; i < SW_COLOR_COUNT; i++)
        assert(c[i] >> 24 == 0xff);
    assert(sw__contrast(c[SW_BASE_CONTENT], c[SW_BASE_100]) >= 4.5f);
    assert(sw__contrast(c[SW_BASE_CONTENT], c[SW_BASE_200]) >= 4.5f);
    assert(sw__contrast(c[SW_BASE_CONTENT], c[SW_BASE_300]) >= 3);
    assert(sw__contrast(c[SW_MUTED], c[SW_BASE_100]) >= 3);
    assert(sw__contrast(c[SW_MUTED], c[SW_BASE_200]) >= 3);
    assert(sw__contrast(c[SW_NEUTRAL], c[SW_NEUTRAL_CONTENT]) >= 4.5f);
    for (size_t i = 0; i < sizeof fills / sizeof fills[0]; i++) {
        uint32_t fill = c[fills[i]], text = c[fills[i] + 1];
        assert(sw__contrast(fill, c[SW_BASE_100]) >= 3);
        assert(sw__contrast(fill, c[SW_BASE_200]) >= 3);
        assert(sw__contrast(fill, text) >= 4.5f);
    }
}

static void test_mapping(void) {
    sw_theme t, old;
    assert(reads(&t, NORD));
    const uint32_t *c = t.colors;
    assert(!t.name);
    assert(c[SW_BASE_100] == 0xff2e3440 && c[SW_BASE_200] == 0xff3b4252);
    assert(c[SW_BASE_CONTENT] == 0xffd8dee9);
    assert(c[SW_PRIMARY] == 0xff81a1c1 && c[SW_SECONDARY] == 0xffb48ead);
    assert(c[SW_ACCENT] == 0xff88c0d0 && c[SW_INFO] == 0xff81a1c1);
    assert(c[SW_SUCCESS] == 0xffa3be8c && c[SW_WARNING] == 0xffebcb8b);
    check_contrast(&t);

    assert(reads(&old, OLD_NORD));
    assert(old.colors[SW_BASE_100] == c[SW_BASE_100]);
    for (int i = SW_PRIMARY; i <= SW_ACCENT_CONTENT; i++)
        assert(old.colors[i] == c[i]);
    assert(old.colors[SW_SUCCESS] == c[SW_SUCCESS]);
    check_contrast(&old);

    assert(reads(&t, LATTE));
    assert(c[SW_BASE_100] == 0xffeff1f5 && c[SW_PRIMARY] == 0xff1e66f5);
    check_contrast(&t);

    /* The least there can be, dark, light and hard to read. */
    assert(reads(&t, "background = '#101010'\nforeground = '#eeeeee'\n"));
    check_contrast(&t);
    assert(reads(&t, "background = '#ffffff'\nforeground = '#222222'\n"));
    check_contrast(&t);
    assert(reads(&t, "background = '#1a1b26'\nforeground = '#30313c'\n"
                     "accent = '#1a1b26'\nred = '#1a1b26'\n"));
    check_contrast(&t);
    /* All one hue: the roles still differ. */
    assert(reads(&t, NORD "magenta = \"#81a1c1\"\ncyan = \"#81a1c1\"\n"));
    assert(c[SW_PRIMARY] != c[SW_SECONDARY]);
    assert(c[SW_PRIMARY] != c[SW_ACCENT]);
    assert(c[SW_SECONDARY] != c[SW_ACCENT]);
}

static uint32_t accent(const char *value) {
    char text[256];
    sw_theme t;
    snprintf(
        text, sizeof text,
        "background = \"#000000\"\nforeground = \"#ffffff\"\naccent = %s\n",
        value);
    return reads(&t, text) ? t.colors[SW_PRIMARY] : 0;
}

static void test_parsing(void) {
    static const char *const good[] = { "\"#81a1c1\"",
                                        "'#81A1C1'",
                                        "#81a1c1",
                                        "\"#81a1c1\" # blue",
                                        "#81a1c1 # blue",
                                        "\"#81a1c1ff\"",
                                        "\"0x81a1c1\"",
                                        "\"0xff81a1c1\"",
                                        "\"rgb(81a1c1)\"",
                                        "\"rgba(81a1c1ee)\"",
                                        "\"rgb(129,161,193)\"",
                                        "\"rgb(129, 161, 193)\"",
                                        "\"rgba(129, 161, 193, 0.9)\"",
                                        "\"#81a1c1\"\r" };
    static const char *const bad[] = { "",
                                       "\"\"",
                                       "\"#81a1c1",
                                       "\"#81a1\"",
                                       "\"#81a1cg\"",
                                       "\"blue\"",
                                       "\"#81a1c1 x\"",
                                       "\"rgb(1, 2)\"",
                                       "\"rgb(300, 0, 0)\"",
                                       "\"rgb(-1, 0, 0)\"",
                                       "\"rgb(81a1c1\"",
                                       "81a1c1" };
    for (size_t i = 0; i < sizeof good / sizeof good[0]; i++)
        assert(accent(good[i]) == 0xff81a1c1);
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++)
        assert(accent(bad[i]) == 0);
    assert(accent("\"#8ac\"") == 0xff88aacc);

    sw_theme t;
    /* What isn't ours is skipped, a table's name too, as in Omarchy. */
    assert(reads(&t, "# a comment = here\n\n[colors]\n\"background\" = "
                     "\"#000\"\n  foreground=\"#fff\"\nicon = \"x\"\n"
                     "list = [\n  1,\n]\n"));
    /* The last wins, but the best name wins over that. */
    assert(reads(&t, "background = '#111111'\nbackground = '#222222'\n"
                     "color0 = '#333333'\nforeground = '#ffffff'"));
    assert(t.colors[SW_BASE_100] == 0xff222222);
    assert(reads(&t, "color0 = '#333333'\nbackground = '#222222'\n"
                     "color7 = '#ffffff'"));
    assert(t.colors[SW_BASE_100] == 0xff222222);

    /* A failure changes nothing. */
    sw_theme before = t;
    assert(!reads(&t, "background = '#111111'\n"));
    assert(!reads(&t, "foreground = '#111111'\n"));
    assert(!reads(&t, ""));
    assert(!reads(&t, NORD "color1 = \"nonsense\"\n"));
    assert(!sw_theme_load(&t, "missing.toml"));
    assert(!sw_theme_load(&t, "."));
    assert(memcmp(&before, &t, sizeof t) == 0);
}

/* Built-in themes come back from a file as they were. */
static void test_save(void) {
    const char *name;
    for (int i = 0; (name = sw_theme_at(i)); i++) {
        const sw_theme *want = sw_theme_find(name);
        sw_theme t;
        assert(sw_theme_save(want, "saved.toml"));
        assert(sw_theme_load(&t, "saved.toml"));
        assert(memcmp(t.colors, want->colors, sizeof t.colors) == 0);
        assert(t.radius == want->radius);
    }
    assert(!sw_theme_find("no-such-theme") && !sw_theme_find(NULL));
    assert(!sw_theme_save(sw_theme_find("nord"), "missing/saved.toml"));
    sw_theme t;
    sw_theme custom = *sw_theme_find("dark");
    custom.colors[SW_PRIMARY] = 0x80123456;
    custom.colors[SW_SECONDARY] = 0;
    custom.colors[SW_BASE_100] = 0x00112233;
    custom.radius = 255;
    assert(sw_theme_save(&custom, "saved.toml"));
    custom.radius = 256;
    assert(!sw_theme_save(&custom, "saved.toml"));
    custom.radius = -1;
    assert(!sw_theme_save(&custom, "saved.toml"));
    assert(sw_theme_load(&t, "saved.toml"));
    assert(t.radius == 255);
    assert(memcmp(t.colors, custom.colors, sizeof t.colors) == 0);
    assert(!reads(&t, NORD "swan_radius = lots\n"));
    assert(!reads(&t, NORD "swan_primary = \"#12\"\n"));
    assert(reads(&t, NORD "swan_primary = \"#123456\"\n"));
    assert(t.colors[SW_PRIMARY] == 0xff123456);
}

static void nothing(sw_ui *ui, void *state) {
    (void)state;
    sw_label(ui, sw_theme_name(ui));
}

static void check_app(sw_app app, const char *name, uint32_t base) {
    sw_ui ui;
    uint32_t pixels[64 * 64];
    app.draw = nothing;
    assert(ui_init(&ui, &app));
    ui.width = ui.height = 64;
    ui_render(&ui, pixels, 64, 64);
    assert(ui.theme->colors[SW_BASE_100] == base);
    assert(strcmp(ui.theme->name, name) == 0);
    assert(pixels[0] == base);
    ui_free(&ui);
}

/* Put a theme where swan-themes and Omarchy do, in one step. */
static void activate(const char *current, const char *name, const char *text) {
    char path[256], next[256];
    run("rm -rf '%s/next-theme'; mkdir -p '%s/next-theme'", current, current);
    snprintf(path, sizeof path, "%s/next-theme/colors.toml", current);
    put(path, text);
    snprintf(next, sizeof next, "%s/next-theme", current);
    snprintf(path, sizeof path, "%s/theme", current);
    if (renameat2(AT_FDCWD, next, AT_FDCWD, path, RENAME_EXCHANGE) != 0)
        assert(rename(next, path) == 0);
    run("rm -rf '%s'", next);
    snprintf(path, sizeof path, "%s/theme.name", current);
    put(path, name);
}

#define SWAN "home/.local/state/swan/current"
#define OMARCHY "home/.local/state/omarchy/current"
#define LEGACY "home/.config/omarchy/current"

static void test_precedence(void) {
    static const sw_theme own = {
        .name = "own",
        .colors = { [SW_BASE_100] = 0xff010203 },
    };
    uint32_t dark = sw_theme_find("dark")->colors[SW_BASE_100];
    uint32_t light = sw_theme_find("light")->colors[SW_BASE_100];
    sw_app none = { 0 };

    check_app(none, "dark", dark);
    activate(LEGACY, "legacy\n", "bg = '#000001'\nfg = '#ffffff'\n");
    check_app(none, "legacy", 0xff000001);
    activate(OMARCHY, "omarchy\n", "bg = '#000002'\nfg = '#ffffff'\n");
    check_app(none, "omarchy", 0xff000002);
    activate(SWAN, "swan\n", "bg = '#000003'\nfg = '#ffffff'\n");
    check_app(none, "swan", 0xff000003);
    /* One that is no good is passed over. */
    put(SWAN "/theme/colors.toml", "bg = '#0000'\n");
    check_app(none, "omarchy", 0xff000002);
    put(SWAN "/theme/colors.toml", "bg = '#000003'\nfg = '#ffffff'\n");

    check_app((sw_app){ .theme = "light" }, "light", light);
    check_app((sw_app){ .custom_theme = &own }, "own", 0xff010203);
    setenv("SWAN_THEME", "light", 1);
    check_app(none, "light", light);
    check_app((sw_app){ .custom_theme = &own }, "light", light);
    setenv("SWAN_THEME", "", 1);
    check_app(none, "swan", 0xff000003);
    unsetenv("SWAN_THEME");

    /* XDG_STATE_HOME moves swan's, but not Omarchy's, and must be a whole
     * path. */
    char state[4096];
    assert(getcwd(state, sizeof state - 16));
    strcat(state, "/state");
    setenv("XDG_STATE_HOME", state, 1);
    check_app(none, "omarchy", 0xff000002);
    activate("state/swan/current", "xdg", "bg='#000004'\nfg='#ffffff'\n");
    check_app(none, "xdg", 0xff000004);
    setenv("XDG_STATE_HOME", "state", 1);
    check_app(none, "swan", 0xff000003);
    unsetenv("XDG_STATE_HOME");
    run("rm -rf home");
    check_app(none, "dark", dark);
    assert(mkdir("home", 0755) == 0);
}

/* Wait for a change and read it, much as the window does. */
static bool changed(struct system_theme *s) {
    struct pollfd p = { .fd = s->fd, .events = POLLIN };
    assert(poll(&p, 1, 2000) == 1);
    usleep(20000);
    char events[4096];
    ssize_t n = read(s->fd, events, sizeof events);
    assert(n > 0);
    return system_theme_changed(s, events, (size_t)n);
}

static bool follows(struct system_theme *s) {
    assert(changed(s));
    return system_theme_reload(s);
}

static bool quiet(struct system_theme *s) {
    struct pollfd p = { .fd = s->fd, .events = POLLIN };
    return poll(&p, 1, 50) == 0;
}

static int count_fds(void) {
    int count = 0;
    for (int fd = 0; fd < 256; fd++)
        count += fcntl(fd, F_GETFD) != -1;
    return count;
}

static void test_following(void) {
    int fds = count_fds();
    struct system_theme a, b;
    const uint32_t *c = a.theme.colors;

    /* From nothing at all: home is empty. */
    system_theme_open(&a);
    system_theme_open(&b);
    assert(strcmp(a.name, "dark") == 0 && quiet(&a));
    put("home/unrelated", "test");
    assert(!changed(&a));
    activate(SWAN, "nord", NORD);
    assert(follows(&a) && follows(&b));
    put(SWAN "/theme/unrelated", "test");
    put(SWAN "/unrelated", "test");
    assert(!changed(&a));
    assert(strcmp(a.name, "nord") == 0 && c[SW_BASE_100] == 0xff2e3440);
    assert(memcmp(c, b.theme.colors, sizeof b.theme.colors) == 0);
    assert(quiet(&a)); /* reading it isn't a change */

    /* Another folder in its place, more than once. */
    for (int i = 0; i < 3; i++) {
        activate(SWAN, "latte", LATTE);
        assert(follows(&a) && c[SW_BASE_100] == 0xffeff1f5);
        activate(SWAN, "nord", NORD);
        assert(follows(&a) && c[SW_BASE_100] == 0xff2e3440);
    }
    /* The file itself: written over, and replaced. */
    put(SWAN "/theme/colors.toml", LATTE);
    assert(follows(&a) && c[SW_BASE_100] == 0xffeff1f5);
    put(SWAN "/theme/new", NORD);
    assert(rename(SWAN "/theme/new", SWAN "/theme/colors.toml") == 0);
    assert(follows(&a) && c[SW_BASE_100] == 0xff2e3440);

    /* Keep the last good one, then recover. */
    put(SWAN "/theme/colors.toml", "background = \"#12");
    assert(!follows(&a) && c[SW_BASE_100] == 0xff2e3440);
    assert(strcmp(a.theme.name, "nord") == 0);
    put(SWAN "/theme/colors.toml", LATTE);
    assert(follows(&a) && c[SW_BASE_100] == 0xffeff1f5);

    /* Omarchy's doesn't matter until swan's has gone. */
    activate(OMARCHY, "omarchy", "bg = '#000002'\nfg = '#ffffff'\n");
    if (!quiet(&a))
        assert(!follows(&a));
    run("rm -rf " SWAN);
    assert(follows(&a) && c[SW_BASE_100] == 0xff000002);
    run("rm -rf home/.local");
    assert(follows(&a) && strcmp(a.name, "dark") == 0);

    /* The old Omarchy's theme was a link. */
    run("mkdir -p themes/one themes/two " LEGACY);
    put("themes/one/colors.toml", NORD);
    put("themes/two/colors.toml", LATTE);
    run("ln -s \"$PWD/themes/one\" " LEGACY "/theme");
    assert(follows(&a) && c[SW_BASE_100] == 0xff2e3440);
    run("ln -sfn \"$PWD/themes/two\" " LEGACY "/theme");
    assert(follows(&a) && c[SW_BASE_100] == 0xffeff1f5);

    system_theme_close(&a);
    system_theme_close(&b);
    assert(count_fds() == fds);

    /* An app that has a theme doesn't watch. */
    sw_app app = { .draw = nothing, .theme = "nord" };
    sw_ui ui;
    assert(ui_init(&ui, &app) && ui.system.fd == -1);
    ui_free(&ui);
    app.theme = NULL;
    assert(ui_init(&ui, &app) && ui.system.fd >= 0);
    ui_free(&ui);
    assert(count_fds() == fds);
}

int main(int argc, char **argv) {
    assert(argc == 2 && chdir(argv[1]) == 0 && mkdir("home", 0755) == 0);
    char home[4096];
    assert(getcwd(home, sizeof home - 8));
    strcat(home, "/home");
    setenv("HOME", home, 1);
    unsetenv("XDG_STATE_HOME");
    unsetenv("SWAN_THEME");
    /* What is wrong with the bad files is only noise here. */
    assert(freopen("messages", "w", stderr));
    setvbuf(stderr, NULL, _IONBF, 0);
    test_mapping();
    test_parsing();
    test_save();
    test_precedence();
    test_following();
    puts("theme-test: ok");
    return 0;
}
