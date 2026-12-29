/* swan install: apps in ~/.local/bin, with an icon and an app menu entry. */
#include "cli.h"
#include <errno.h>
#include <regex.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

/* The shaded origami swan, the icon for an app with no NAME.svg of its own. */
/* clang-format off */
static const char LOGO[] =
    "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 560 560\">\n"
    "<g transform=\"translate(0,60) scale(0.1,-0.1) translate(0,-4400)\">\n"
    "<path fill=\"#88c0d0\" d=\"M4120 4236 l0 -4 29 -138 30 -139 26 -120 26 -120 11 -42 10 -43 12\n"
    "0 11 0 425 -114 425 -114 108 -30 107 -29 0 6 0 6 -78 91 -77 90 -196 230\n"
    "-196 229 -44 48 -44 48 -290 74 -290 75 -2 0 -3 0 0 -4z\"/>\n"
    "<path fill=\"#8fbcbb\" d=\"M3858 4043 l-156 -158 -141 -159 -141 -159 2 -2 3 -2 323 -216 323\n"
    "-216 4 12 3 12 16 110 17 110 19 130 19 130 -62 283 -61 282 -5 0 -6 0 -157\n"
    "-157z\"/>\n"
    "<path fill=\"#81a1c1\" d=\"M3403 3448 l4 -13 91 -290 91 -290 70 -225 70 -225 104 -340 105\n"
    "-340 25 -80 26 -80 71 -225 71 -225 125 -384 125 -384 9 9 8 9 155 270 155\n"
    "270 147 255 147 255 30 52 30 53 -128 197 -128 198 -311 470 -311 470 -55 82\n"
    "-55 82 -330 221 -329 220 -8 0 -9 0 5 -12z\"/>\n"
    "<path fill=\"#5e81ac\" d=\"M1049 2828 l29 -53 249 -460 250 -460 93 -180 92 -180 201 -385 200\n"
    "-385 27 -47 26 -48 728 722 727 721 -13 7 -13 8 -145 42 -145 42 -545 163\n"
    "-545 163 -585 180 -585 180 -28 11 -28 11 -10 0 -9 0 29 -52z\"/>\n"
    "<path fill=\"#4c566a\" d=\"M3229 1449 l-504 -512 -405 -395 -405 -396 -3 -5 -2 -6 182 7 183 7\n"
    "540 15 540 16 205 10 205 10 259 10 259 9 4 5 4 4 -81 253 -81 254 -84 260\n"
    "-83 260 -62 195 -62 195 -50 155 -50 155 -3 3 -2 3 -504 -512z\"/>\n"
    "<path fill=\"#434c5e\" d=\"M1205 1579 l-260 -39 -260 -34 -260 -34 -100 -13 -99 -12 44 -36 44\n"
    "-36 426 -354 425 -355 289 -248 288 -249 8 3 7 3 184 177 184 178 -49 92 -49\n"
    "93 -105 190 -104 190 -53 95 -53 95 -94 165 -93 165 -30 2 -30 2 -260 -40z\"/>\n"
    "</g>\n"
    "</svg>\n";
/* clang-format on */

static char *icon_file(const char *name) {
    return fmt("%s/swan-%s.svg", places.icons, name);
}

static char *entry_file(const char *name) {
    return fmt("%s/swan-%s.desktop", places.apps, name);
}

/* The app's title: the .name its sw_app sets on its own line, or "". An escaped
 * backslash stays as it is, since a menu entry writes it the same way. */
static char *app_title(const char *source) {
    const char *at = read_file(source, NULL);
    regex_t pattern;
    regmatch_t part[3];
    char *line, *title = NULL;

    if (regcomp(&pattern,
                "^[[:space:]]*\\.name[[:space:]]*=[[:space:]]*"
                "\"([^\"\\]*(\\\\.[^\"\\]*)*)\"",
                REG_EXTENDED)) {
        return fmt("%s", "");
    }
    while (!title && (line = next_line(&at))) {
        if (regexec(&pattern, line, 3, part, 0) == 0) {
            title = text_copy(line + part[1].rm_so,
                              (size_t)(part[1].rm_eo - part[1].rm_so));
        }
    }
    regfree(&pattern);
    if (!title) {
        return fmt("%s", "");
    }
    char *to = title;
    for (const char *from = title; *from; from++) {
        if (from[0] == '\\' && from[1] == '"') {
            from++;
        }
        *to++ = *from;
    }
    *to = 0;
    return title;
}

/* Replaces an earlier one: NAME.svg from next to the source, else the swan
 * logo. */
static void install_icon(const char *name) {
    const char *own = fmt("%s/%s.svg", dir_name(project.sources.at[0]), name);

    make_dirs(places.icons);
    if (is_file(own)) {
        copy_file(own, icon_file(name));
    } else {
        write_file(icon_file(name), LOGO);
    }
}

/* The title is also the window's app_id, so StartupWMClass lets taskbars match
 * the window to the entry. A dock isn't something to open from a menu, but
 * keeps its entry for taskbars and swan install. */
static void install_entry(const char *name, const char *title, bool dock) {
    const char *exe = fmt("%s/%s", places.bin, name);

    if (strpbrk(exe, "\"\\`$")) {
        die("can't write an app menu entry for %s: the path has quotes, "
            "backslashes, backquotes or dollar signs",
            pretty(exe));
    }
    make_dirs(places.apps);
    const char *quote = strchr(exe, ' ') ? "\"" : "";
    write_file(entry_file(name),
               fmt("[Desktop Entry]\nType=Application\nName=%s\n"
                   "Exec=%s%s%s\nIcon=swan-%s\nStartupWMClass=%s\n"
                   "Terminal=false\nCategories=Utility;\n%s",
                   title, quote, exe, quote, name, title,
                   dock ? "NoDisplay=true\n" : ""));
}

/* Tells the desktop about changed icons and entries. Skipped silently when the
 * tools are missing or the folders don't exist yet. */
static void refresh_caches(void) {
    const char *theme = fmt("%s/icons/hicolor", places.data);
    struct list icons = { 0 }, entries = { 0 };

    if (have("gtk-update-icon-cache") &&
        is_file(fmt("%s/index.theme", theme))) {
        add_each(&icons, "gtk-update-icon-cache", "-q", theme, NULL);
        run(&icons, RUN_OUTPUT, NULL);
    }
    if (have("update-desktop-database") && is_dir(places.apps)) {
        add_each(&entries, "update-desktop-database", "-q", places.apps, NULL);
        run(&entries, RUN_OUTPUT, NULL);
    }
}

static bool on_path(const char *dir) {
    const char *path = getenv("PATH");

    return path && strstr(fmt(":%s:", path), fmt(":%s:", dir));
}

/* Builds, installs and adds the app to the app menu. An update does it only for
 * an app that is installed already. */
static void install_add(const struct list *args, bool update) {
    struct build_args build = parse_build_args(args);

    find_root();
    collect_sources(&build.files);
    const char *name = app_name(), *source = project.sources.at[0];
    const char *installed = fmt("%s/%s", places.bin, name);
    if (update && !(is_file(installed) && is_file(entry_file(name)))) {
        const char *ui = ui_name(source);
        die("%s isn't installed. To install it: swan install add %s%s%s", name,
            ui, strcmp(ui, name) ? " -o " : "", strcmp(ui, name) ? name : "");
    }
    resolve_lib(false);
    const char *out = in_root(fmt(".build/release/%s", name));
    if (!compile(MODE_RELEASE, out, NULL)) {
        quit(1);
    }
    make_dirs(places.bin);
    copy_file(out, installed);
    say("%s %s (%ld KB)", update ? "updated" : "installed", pretty(installed),
        size_kb(out));
    install_icon(name);
    const char *title = app_title(source);
    if (!*title) {
        note("no .name in %s, so the menu shows %s, and taskbars look for a "
             "window called %s. To change them, put .name = \"...\" on its own "
             "line in sw_app.",
             pretty(source), name, name);
        title = name;
    }
    /* Only an app that calls sw_dock links the protocol. */
    bool dock = file_has(out, "zwlr_layer_shell_v1");
    install_entry(name, title, dock);
    if (dock) {
        say("%s is a dock, so it isn't in the app menu", name);
    } else if (!update) {
        say("added %s to the app menu", pretty(entry_file(name)));
    }
    refresh_caches();
    if (update) {
        return;
    }
    if (!on_path(places.bin)) {
        warn("%s isn't on your PATH. Add it in your shell's config, e.g.: "
             "export "
             "PATH=\"$HOME/.local/bin:$PATH\"",
             pretty(places.bin));
    }
    say("To start it with your session, add it to your compositor's config. "
        "For "
        "Hyprland:");
    say("  exec-once = %s", name);
}

static bool remove_file(const char *path) {
    struct stat st;

    if (lstat(path, &st) < 0) {
        return false;
    }
    if (unlink(path) < 0) {
        die("can't remove %s: %s", pretty(path), strerror(errno));
    }
    say("removed %s", pretty(path));
    return true;
}

/* Removes the binary, icon and app menu entry, and with --purge the settings.
 * Fails if there was nothing to remove. */
static void install_rm(const struct list *args) {
    const char *name = NULL;
    bool purge = false;

    for (int i = 0; i < args->count; i++) {
        const char *arg = args->at[i];
        if (!strcmp(arg, "--purge")) {
            purge = true;
        } else if (*arg == '-') {
            die("unknown option %s (see: swan help install)", arg);
        } else if (!*arg || strchr(arg, '/') || !strcmp(arg, ".") ||
                   !strcmp(arg, "..")) {
            die("%s isn't an app name", arg);
        } else if (name) {
            die("rm takes one app name");
        } else {
            name = arg;
        }
    }
    if (!name) {
        die("name the app to remove, e.g.: swan install rm clock");
    }
    const char *folder = fmt("%s/%s", places.prefs, name);
    const char *prefs = fmt("%s/%s.toml", folder, name);
    bool removed = remove_file(fmt("%s/%s", places.bin, name));
    removed |= remove_file(icon_file(name));
    removed |= remove_file(entry_file(name));
    if (purge) {
        removed |= remove_file(prefs);
    }
    if (!removed && !purge && is_file(prefs)) {
        die("%s isn't installed, but its settings are in %s. To remove them: "
            "swan "
            "install rm %s --purge",
            name, pretty(prefs), name);
    }
    if (!removed) {
        die("%s isn't installed in %s", name, pretty(places.bin));
    }
    if (purge) {
        /* The folder may be another program's too, so it goes only when it is
         * empty. */
        rmdir(folder);
    } else if (is_file(prefs)) {
        say("kept its settings in %s (--purge removes them too)",
            pretty(prefs));
    }
    refresh_caches();
}

/* The apps swan installed, from their app menu entries. */
static void install_ls(const struct list *args) {
    struct list files = names_in(places.apps, ".desktop");
    bool found = false;

    if (args->count) {
        die("ls takes no arguments");
    }
    for (int i = 0; i < files.count; i++) {
        const char *path = fmt("%s/%s", places.apps, files.at[i]);
        const char *at = is_file(path) ? read_file(path, NULL) : NULL;
        const char *title = NULL, *exe = NULL;
        bool dock = false;
        char *line;
        if (!starts(files.at[i], "swan-") || !at) {
            continue;
        }
        while ((line = next_line(&at))) {
            if (!title && starts(line, "Name=")) {
                title = line + strlen("Name=");
            } else if (!exe && starts(line, "Exec=")) {
                char *to = line + strlen("Exec=");
                exe = to;
                for (const char *from = to; *from; from++) {
                    if (*from != '"') {
                        *to++ = *from;
                    }
                }
                *to = 0;
            } else if (!strcmp(line, "NoDisplay=true")) {
                dock = true;
            }
        }
        const char *name = files.at[i] + strlen("swan-");
        printf("%-16.*s %-20s %s%s\n", (int)(strlen(name) - strlen(".desktop")),
               name, title ? title : "", pretty(exe ? exe : ""),
               dock ? " (dock)" : "");
        found = true;
    }
    if (!found) {
        say("no apps installed with swan install");
    }
}

void cmd_install(const struct list *args) {
    const char *what = args->count ? args->at[0] : "";
    struct list rest = { 0 };

    for (int i = 1; i < args->count; i++) {
        add(&rest, args->at[i]);
    }
    if (!strcmp(what, "add") || !strcmp(what, "update")) {
        install_add(&rest, !strcmp(what, "update"));
    } else if (!strcmp(what, "rm")) {
        install_rm(&rest);
    } else if (!strcmp(what, "ls")) {
        install_ls(&rest);
    } else if (!*what || !strcmp(what, "-h") || !strcmp(what, "--help")) {
        help("install");
    } else if (*what == '-') {
        die("unknown option %s (see: swan help install)", what);
    } else {
        die("swan install takes add, update, rm or ls. To install %s, run: "
            "swan "
            "install add %s",
            what, what);
    }
}
