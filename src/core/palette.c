/* Themes in files: Omarchy's colors.toml, read into a sw_theme and written
 * from one. https://github.com/omacom/omarchy/blob/quattro/docs/theming.md
 *
 * As in Omarchy, a line is key = "value", and lines and keys that mean nothing
 * here are skipped. The names since "color0" have changed, so each colour is
 * looked for under several. A file needs a background and a foreground. What
 * else is missing is worked out, but a colour that can't be read is an error:
 * the file may be half written.
 *
 * Swan has roles that Omarchy lacks. To say exactly what they are, a file can
 * have swan_primary, swan_base_200 and so on, and swan_radius. Omarchy ignores
 * them. sw_theme_save writes them all, so a theme comes back as it was. */
#include "ui.h"
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum palette_color {
    PALETTE_BACKGROUND,
    PALETTE_FOREGROUND,
    PALETTE_RAISED,
    PALETTE_DIM,
    PALETTE_ACCENT,
    PALETTE_RED,
    PALETTE_GREEN,
    PALETTE_YELLOW,
    PALETTE_BLUE,
    PALETTE_MAGENTA,
    PALETTE_CYAN,
    PALETTE_COUNT
};

enum { PALETTE_NAMES = 4, PALETTE_MAX_BYTES = 64 * 1024 };

/* The best name first. */
static const char *const palette_names[PALETTE_COUNT][PALETTE_NAMES] = {
    [PALETTE_BACKGROUND] = { "background", "bg", "color0" },
    [PALETTE_FOREGROUND] = { "foreground", "fg", "color7" },
    [PALETTE_RAISED] = { "lighter_background", "lighter_bg" },
    [PALETTE_DIM] = { "dark_foreground", "dark_fg", "muted", "color8" },
    [PALETTE_ACCENT] = { "accent" },
    [PALETTE_RED] = { "red", "color1" },
    [PALETTE_GREEN] = { "green", "color2" },
    [PALETTE_YELLOW] = { "yellow", "color3" },
    [PALETTE_BLUE] = { "blue", "color4" },
    [PALETTE_MAGENTA] = { "magenta", "purple", "color5" },
    [PALETTE_CYAN] = { "cyan", "color6" },
};

static const char *const palette_roles[SW_COLOR_COUNT] = {
    [SW_PRIMARY] = "primary",     [SW_PRIMARY_CONTENT] = "primary_content",
    [SW_SECONDARY] = "secondary", [SW_SECONDARY_CONTENT] = "secondary_content",
    [SW_ACCENT] = "accent",       [SW_ACCENT_CONTENT] = "accent_content",
    [SW_NEUTRAL] = "neutral",     [SW_NEUTRAL_CONTENT] = "neutral_content",
    [SW_BASE_100] = "base_100",   [SW_BASE_200] = "base_200",
    [SW_BASE_300] = "base_300",   [SW_BASE_CONTENT] = "base_content",
    [SW_INFO] = "info",           [SW_INFO_CONTENT] = "info_content",
    [SW_SUCCESS] = "success",     [SW_SUCCESS_CONTENT] = "success_content",
    [SW_WARNING] = "warning",     [SW_WARNING_CONTENT] = "warning_content",
    [SW_ERROR] = "error",         [SW_ERROR_CONTENT] = "error_content",
    [SW_MUTED] = "muted",
};

/* What a file says. A colour is 0 until it is given, as those are opaque. */
struct palette {
    uint32_t colors[PALETTE_COUNT];
    int names[PALETTE_COUNT]; /* which of the names gave it */
    uint32_t roles[SW_COLOR_COUNT];
    bool present[SW_COLOR_COUNT];
    int radius; /* or -1 */
};

/* Contrast. */

/* WCAG's relative luminance, 0 to 1. */
static float palette_luminance(uint32_t c) {
    static const float weights[] = { 0.2126f, 0.7152f, 0.0722f };
    float sum = 0;
    for (int i = 0; i < 3; i++) {
        float v = (float)((c >> (16 - 8 * i)) & 0xff) / 255;
        v = v <= 0.03928f ? v / 12.92f : powf((v + 0.055f) / 1.055f, 2.4f);
        sum += weights[i] * v;
    }
    return sum;
}

float sw__contrast(uint32_t a, uint32_t b) {
    float la = palette_luminance(a), lb = palette_luminance(b);
    return la > lb ? (la + 0.05f) / (lb + 0.05f) : (lb + 0.05f) / (la + 0.05f);
}

/* Black or white, whichever is easier to read on bg. */
static uint32_t palette_ink(uint32_t bg) {
    return sw__contrast(bg, 0xffffffff) > sw__contrast(bg, 0xff000000)
               ? 0xffffffff
               : 0xff000000;
}

/* color, moved towards black or white until it can be told from both. */
static uint32_t palette_readable(uint32_t color, uint32_t a, uint32_t b,
                                 float min) {
    uint32_t ink = palette_ink(a), c = color;
    for (int i = 1; i <= 20; i++) {
        if (sw__contrast(c, a) >= min && sw__contrast(c, b) >= min)
            break;
        c = sw_mix(color, ink, (float)i / 20);
    }
    return c;
}

/* The text to put on bg: one of the theme's own colours if that is readable. */
static uint32_t palette_content(uint32_t bg, uint32_t a, uint32_t b) {
    uint32_t best = sw__contrast(bg, a) > sw__contrast(bg, b) ? a : b;
    return sw__contrast(bg, best) >= 4.5f ? best : palette_ink(bg);
}

/* Parsing. */

/* #rgb, #rrggbb, #rrggbbaa, 0xrrggbb, 0xaarrggbb, rgb(r, g, b), rgb(rrggbb)
 * and their rgba, all without the alpha. 0 if s is none of these. */
static uint32_t palette_color(const char *s) {
    static const char digits[] = "0123456789abcdefABCDEF";
    unsigned r, g, b;
    int end = 0;

    if ((sscanf(s, "rgb(%3u ,%3u ,%3u )%n", &r, &g, &b, &end) == 3 ||
         sscanf(s, "rgba(%3u ,%3u ,%3u ,%*[0-9.% ])%n", &r, &g, &b, &end) ==
             3) &&
        end && !s[end] && r < 256 && g < 256 && b < 256)
        return 0xff000000 | r << 16 | g << 8 | b;

    bool alpha_first = false;
    const char *tail = "";
    if (*s == '#') {
        s++;
    } else if (strncmp(s, "0x", 2) == 0) {
        s += 2;
        alpha_first = true;
    } else if (strncmp(s, "rgb(", 4) == 0) {
        s += 4;
        tail = ")";
    } else if (strncmp(s, "rgba(", 5) == 0) {
        s += 5;
        tail = ")";
    } else {
        return 0;
    }
    size_t len = strspn(s, digits);
    if (strcmp(s + len, tail) != 0)
        return 0;
    uint32_t v = (uint32_t)strtoul(s, NULL, 16);
    if (len == 3)
        return 0xff000000 | (v >> 8) * 0x110000 | (v >> 4 & 0xf) * 0x1100 |
               (v & 0xf) * 0x11;
    if (len == 6 || (len == 8 && alpha_first))
        return 0xff000000 | v;
    return len == 8 ? 0xff000000 | v >> 8 : 0;
}

/* s without the space around it, and cut off there. */
static char *palette_trim(char *s) {
    s += strspn(s, " \t\r");
    size_t len = strlen(s);
    while (len && strchr(" \t\r", s[len - 1]))
        len--;
    s[len] = 0;
    return s;
}

/* The value without its quotes, or a comment after it; NULL if a quote is
 * never closed. */
static char *palette_value(char *s) {
    if (*s == '"' || *s == '\'') {
        char *end = strchr(s + 1, *s);
        if (!end)
            return NULL;
        *end = 0;
        return s + 1;
    }
    for (char *p = s; *p; p++) {
        if (p > s && *p == '#' && (p[-1] == ' ' || p[-1] == '\t')) {
            *p = 0;
            break;
        }
    }
    return palette_trim(s);
}

/* Take in key = value. False if it is ours, and the value is no good. */
static bool palette_take(struct palette *p, const char *key, char *text) {
    uint32_t *color = NULL;
    if (strncmp(key, "swan_", 5) == 0) {
        if (strcmp(key + 5, "radius") == 0) {
            char *value = palette_value(text), *end;
            long n = value ? strtol(value, &end, 10) : -1;
            if (n < 0 || n > 255 || end == value || *end)
                return false;
            p->radius = (int)n;
            return true;
        }
        for (int i = 0; i < SW_COLOR_COUNT; i++) {
            if (strcmp(key + 5, palette_roles[i]) != 0)
                continue;
            char *value = palette_value(text);
            uint32_t rgb = value ? palette_color(value) : 0;
            if (!rgb)
                return false;
            /* Swan roles can carry straight alpha, even transparent black. */
            p->present[i] = true;
            p->roles[i] = strncmp(value, "0x", 2) == 0 && strlen(value) == 10
                              ? (uint32_t)strtoul(value + 2, NULL, 16)
                              : rgb;
            return true;
        }
    }
    for (int i = 0; i < PALETTE_COUNT; i++) {
        for (int n = 0; n < PALETTE_NAMES && palette_names[i][n]; n++) {
            if (strcmp(key, palette_names[i][n]) != 0)
                continue;
            if (p->colors[i] && p->names[i] < n) {
                /* A better name has given it, but check this. */
                char *value = palette_value(text);
                return value && palette_color(value);
            }
            p->names[i] = n;
            color = &p->colors[i];
        }
    }
    if (!color)
        return true;
    char *value = palette_value(text);
    *color = value ? palette_color(value) : 0;
    return *color != 0;
}

/* Read text, which this changes. Writes what is wrong with it to why, if
 * anything is. */
static bool palette_parse(struct palette *p, char *text, char *why,
                          size_t size) {
    *p = (struct palette){ .radius = -1 };
    for (int line = 1; text; line++) {
        char *next = strchr(text, '\n');
        if (next)
            *next++ = 0;
        char *equals = strchr(text, '=');
        text = palette_trim(text);
        if (equals && *text != '#') {
            *equals = 0;
            char *key = palette_trim(text);
            size_t len = strlen(key);
            if (len > 1 && (*key == '"' || *key == '\'') &&
                key[len - 1] == *key) {
                key[len - 1] = 0;
                key++;
            }
            if (!palette_take(p, key, palette_trim(equals + 1))) {
                snprintf(why, size,
                         "line %d: %s has a value that swan can't read", line,
                         key);
                return false;
            }
        }
        text = next;
    }
    if (!p->colors[PALETTE_BACKGROUND] || !p->colors[PALETTE_FOREGROUND]) {
        snprintf(why, size, "there is no %s colour",
                 p->colors[PALETTE_BACKGROUND] ? "foreground" : "background");
        return false;
    }
    return true;
}

/* Mapping. */

/* Set a role to what the file says it is, or else to color. */
static uint32_t palette_set(const struct palette *p, sw_theme *theme,
                            sw_color role, uint32_t color) {
    return theme->colors[role] = p->present[role] ? p->roles[role] : color;
}

/* The first of these that the palette has and the theme doesn't use yet. */
static uint32_t palette_pick(const struct palette *p, const sw_theme *theme,
                             const enum palette_color *from, int count,
                             uint32_t otherwise) {
    for (int i = 0; i < count; i++) {
        uint32_t c = p->colors[from[i]];
        if (c && c != p->colors[PALETTE_ACCENT] &&
            c != theme->colors[SW_SECONDARY])
            return c;
    }
    return otherwise;
}

/* Omarchy's colours in swan's roles. Whether a theme is light follows from its
 * background, so mode and light.mode aren't needed. */
static void palette_map(const struct palette *p, sw_theme *theme) {
    const uint32_t *c = p->colors;
    uint32_t back = c[PALETTE_BACKGROUND], text = c[PALETTE_FOREGROUND];
    bool light = palette_ink(back) == 0xff000000;
    /* For the hues that it lacks. */
    const uint32_t *spare = theme_find(light ? "light" : "dark")->colors;

    theme->name = NULL;
    theme->radius = p->radius >= 0 ? p->radius : 6;
    memset(theme->colors, 0, sizeof theme->colors);

    /* The backgrounds are steps from the window's towards the text. */
    uint32_t base = palette_set(p, theme, SW_BASE_100, back);
    uint32_t raised = c[PALETTE_RAISED];
    if (!raised || raised == back || sw__contrast(raised, text) < 4.5f)
        raised = sw_mix(back, text, 0.07f);
    raised = palette_set(p, theme, SW_BASE_200, raised);
    uint32_t edge =
        palette_set(p, theme, SW_BASE_300, sw_mix(raised, text, 0.1f));
    text = palette_readable(text, base, raised, 4.5f);
    text = palette_readable(text, edge, edge, 3);
    text = palette_set(p, theme, SW_BASE_CONTENT, text);
    palette_set(p, theme, SW_MUTED,
                palette_readable(c[PALETTE_DIM] ? c[PALETTE_DIM]
                                                : sw_mix(text, base, 0.35f),
                                 base, raised, 4));

    static const enum palette_color second[] = { PALETTE_MAGENTA, PALETTE_BLUE,
                                                 PALETTE_CYAN };
    static const enum palette_color third[] = { PALETTE_CYAN, PALETTE_BLUE,
                                                PALETTE_GREEN };
    uint32_t primary = c[PALETTE_ACCENT] ? c[PALETTE_ACCENT]
                       : c[PALETTE_BLUE] ? c[PALETTE_BLUE]
                                         : spare[SW_PRIMARY];
    /* In this order, as the third must differ from the second. */
    theme->colors[SW_SECONDARY] =
        palette_pick(p, theme, second, 3, spare[SW_SECONDARY]);
    uint32_t fills[][2] = {
        { SW_PRIMARY, primary },
        { SW_SECONDARY, theme->colors[SW_SECONDARY] },
        { SW_ACCENT, palette_pick(p, theme, third, 3, spare[SW_ACCENT]) },
        { SW_INFO, c[PALETTE_BLUE] },
        { SW_SUCCESS, c[PALETTE_GREEN] },
        { SW_WARNING, c[PALETTE_YELLOW] },
        { SW_ERROR, c[PALETTE_RED] },
    };
    /* These are text and thin lines too, so they must show on a panel. Each
     * role is followed by its _content. */
    for (size_t i = 0; i < sizeof fills / sizeof fills[0]; i++) {
        sw_color role = (sw_color)fills[i][0];
        uint32_t fill = fills[i][1] ? fills[i][1] : spare[role];
        fill = palette_set(p, theme, role,
                           palette_readable(fill, base, raised, 3));
        palette_set(p, theme, role + 1, palette_content(fill, base, text));
    }
    uint32_t neutral = palette_set(p, theme, SW_NEUTRAL,
                                   light ? sw_mix(text, base, 0.1f) : edge);
    palette_set(p, theme, SW_NEUTRAL_CONTENT,
                palette_content(neutral, base, text));
}

/* Files. */

enum palette_status sw__palette_read(sw_theme *theme, const char *path,
                                     char *why, size_t size) {
    FILE *f = fopen(path, "rb");
    if (!f) {
        bool missing = errno == ENOENT || errno == ENOTDIR;
        snprintf(why, size, "%s", strerror(errno));
        return missing ? PALETTE_MISSING : PALETTE_BROKEN;
    }
    enum palette_status status = PALETTE_BROKEN;
    char *text = malloc(PALETTE_MAX_BYTES + 1);
    size_t len = text ? fread(text, 1, PALETTE_MAX_BYTES + 1, f) : 0;
    if (!text || ferror(f)) {
        snprintf(why, size, "%s", strerror(errno));
    } else if (len > PALETTE_MAX_BYTES || memchr(text, 0, len)) {
        snprintf(why, size, "it isn't a colors.toml");
    } else {
        struct palette p;
        text[len] = 0;
        if (palette_parse(&p, text, why, size)) {
            palette_map(&p, theme);
            status = PALETTE_READ;
        }
    }
    free(text);
    fclose(f);
    return status;
}

bool sw_theme_load(sw_theme *theme, const char *path) {
    char why[160];
    if (sw__palette_read(theme, path, why, sizeof why) == PALETTE_READ)
        return true;
    fprintf(stderr, "swan: %s: %s\n", path, why);
    return false;
}

bool sw_theme_save(const sw_theme *theme, const char *path) {
    if (theme->radius < 0 || theme->radius > 255) {
        fprintf(stderr, "swan: cannot write %s: radius must be 0 to 255\n",
                path);
        return false;
    }
    /* Omarchy's names for the closest roles, for whatever else reads it. */
    static const struct {
        const char *key;
        sw_color role;
    } keys[] = {
        { "accent", SW_PRIMARY },
        { "selection", SW_BASE_300 },
        { "muted", SW_MUTED },
        { "background", SW_BASE_100 },
        { "lighter_background", SW_BASE_200 },
        { "foreground", SW_BASE_CONTENT },
        { "red", SW_ERROR },
        { "yellow", SW_WARNING },
        { "green", SW_SUCCESS },
        { "cyan", SW_ACCENT },
        { "blue", SW_INFO },
        { "magenta", SW_SECONDARY },
    };
    const uint32_t *c = theme->colors;
    FILE *f = fopen(path, "wb");
    if (f) {
        bool light = palette_ink(c[SW_BASE_100]) == 0xff000000;
        fprintf(f, "mode = \"%s\"\n", light ? "light" : "dark");
        for (size_t i = 0; i < sizeof keys / sizeof keys[0]; i++)
            fprintf(f, "%s = \"#%06x\"\n", keys[i].key,
                    (unsigned)(c[keys[i].role] & 0xffffff));
        fprintf(f, "\n# Swan's own roles. Other apps ignore them.\n");
        for (int i = 0; i < SW_COLOR_COUNT; i++) {
            if ((c[i] >> 24) == 255)
                fprintf(f, "swan_%s = \"#%06x\"\n", palette_roles[i],
                        (unsigned)(c[i] & 0xffffff));
            else
                fprintf(f, "swan_%s = \"0x%08x\"\n", palette_roles[i],
                        (unsigned)c[i]);
        }
        fprintf(f, "swan_radius = %d\n", theme->radius);
        bool ok = !ferror(f);
        if (fclose(f) == 0 && ok)
            return true;
    }
    fprintf(stderr, "swan: cannot write %s: %s\n", path, strerror(errno));
    return false;
}
