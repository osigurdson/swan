/* swan init: sets a folder up, and brings what it wrote up to date. */
#include "cli.h"
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

const char DEFAULT_CLANGD[] =
    "# swan run and swan build keep .build/compile_commands.json up to date.\n"
    "CompileFlags:\n"
    "  CompilationDatabase: .build";

/* Files that swan writes and the user may edit end with a line that has the
 * checksum of the rest, as swan wrote it. So --update can tell an edited file,
 * and which version it came from. */
static const char STAMP[] = "From swan init, checksum ";

static uint32_t file_checksum(const char *path) {
    size_t len;
    const char *data = read_file(path, &len);

    return data ? checksum(data, len) : checksum("", 0);
}

/* What the project's file is to hold, for a template. */
static char *stamped(const char *source, const char *name) {
    const char *text = read_file(source, NULL);
    bool page = ends(name, ".md");

    if (!text) {
        die("can't read %s: %s", pretty(source), strerror(errno));
    }
    return fmt(
        "%s%s%s%u. swan init --update replaces this file unless you edit "
        "it.%s\n",
        text, page ? "\n<!-- " : "# ", STAMP, file_checksum(source),
        page ? " -->" : "");
}

/* The checksum in that line, or "". The user may have added more below. */
static char *stamp_of(const char *path) {
    const char *at = read_file(path, NULL);
    char *line, *stamp = fmt("%s", "");

    while ((line = next_line(&at))) {
        const char *next = line;
        while ((next = strstr(next, STAMP))) {
            next += strlen(STAMP);
            size_t len = strspn(next, "0123456789");
            if (len && starts(next + len, ". ")) {
                stamp = text_copy(next, len);
            }
        }
    }
    return stamp;
}

static bool is_stamp(const char *stamp, uint32_t sum) {
    return !strcmp(stamp, fmt("%u", sum));
}

/* Is the file as swan wrote it? */
static bool unedited(const char *path) {
    size_t len;
    const char *data = read_file(path, &len), *stamp = stamp_of(path);

    if (!data || !*stamp) {
        return false;
    }
    /* Without the last line, and in a page the empty one before it. */
    for (int lines = ends(path, ".md") ? 2 : 1; lines && len; lines--) {
        len--;
        while (len && data[len - 1] != '\n') {
            len--;
        }
    }
    return is_stamp(stamp, checksum(data, len));
}

/* Is the project's file from another version than this template? */
static bool outdated(const char *source, const char *name) {
    const char *path = in_root(name);

    return is_file(source) && is_file(path) && !same_files(source, path) &&
           !is_stamp(stamp_of(path), file_checksum(source));
}

/* Brings the project's file up to date. One the user has edited stays, and the
 * new one goes beside it. One that isn't there stays away. */
static void update_file(char **updated, const char *source, const char *name) {
    const char *path = in_root(name), *beside = fmt("%s.new", path);

    if (!outdated(source, name)) {
        return;
    }
    const char *text = stamped(source, name);
    if (unedited(path)) {
        write_file(path, text);
        *updated = fmt("%s %s", *updated, name);
        return;
    }
    const char *offered = read_file(beside, NULL);
    if (!offered || strcmp(offered, text)) {
        write_file(beside, text);
        *updated = fmt("%s %s.new", *updated, name);
    }
    say("kept your %s, as it may have your edits. Take what you want from "
        "%s.new, then replace yours or delete it",
        name, name);
}

static bool git_has(const char *name) {
    struct list known = { 0 }, clean = { 0 };

    add_each(&known, "git", "-C", project.root, "ls-files", "--error-unmatch",
             "--", name, NULL);
    add_each(&clean, "git", "-C", project.root, "diff", "--quiet", "HEAD", "--",
             name, NULL);
    return run(&known, RUN_BOTH, NULL) == 0 && run(&clean, RUN_BOTH, NULL) == 0;
}

/* The same for a library file of a --project folder, which is swan's own. Git
 * can bring an old one back; without that it is kept as FILE.old. */
static void update_library_file(char **updated, const char *source,
                                const char *name) {
    const char *path = in_root(name), *old = fmt("%s.old", path);

    if (!is_file(source) || !is_file(path) || same_files(source, path)) {
        return;
    }
    if (!git_has(name)) {
        if (exists(old)) {
            die("%s isn't committed in git, and %s.old is there already. "
                "Commit or "
                "move them, then run this again",
                name, name);
        }
        copy_file(path, old);
        say("kept the old %s as %s.old, since git doesn't have it", name, name);
    }
    copy_file(source, path);
    *updated = fmt("%s %s", *updated, name);
}

/* The library of a --project folder. One from before swan came compiled moves
 * over: swan.o takes the place of swan.c, and the Makefile's rule changes. */
static void update_library(char **updated, const char *now) {
    bool new = !now || !strcmp(now, "swan.c");
    char *makefile = new ? moved_makefile() : "";

    if (!is_file(fmt("%s/lib/swan.o", project.lib))) {
        die("%s has no compiled library; install swan again",
            pretty(project.lib));
    }
    if (!makefile) {
        die("swan comes compiled now, as swan.o in place of swan.c, and this "
            "project's Makefile compiles swan.c in its own way. Change it to "
            "link swan.o, without a mention of swan.c, then run this again");
    }
    if (now && new && exists(in_root("swan.c.old")) && !git_has("swan.c")) {
        die("swan.c isn't committed in git, and swan.c.old is there already. "
            "Commit or move them, then run this again");
    }
    for (int i = 0; LIBRARY_FILES[i][0]; i++) {
        const char *name = LIBRARY_FILES[i][0];
        const char *source = fmt("%s/%s", project.lib, LIBRARY_FILES[i][1]);
        if (new && !exists(in_root(name)) && is_file(source)) {
            copy_file(source, in_root(name));
            *updated = fmt("%s %s", *updated, name);
        } else {
            update_library_file(updated, source, name);
        }
    }
    if (!new) {
        return;
    }
    ignore("!/swan.o");
    if (*makefile) {
        write_file(in_root("Makefile"), makefile);
        *updated = fmt("%s Makefile", *updated);
    }
    if (is_file(in_root("swan.c"))) {
        if (!git_has("swan.c")) {
            move_file(in_root("swan.c"), in_root("swan.c.old"));
            say("kept the old swan.c as swan.c.old, since git doesn't have it");
        } else {
            unlink(in_root("swan.c"));
        }
    }
    say("swan comes compiled now: swan.o has taken the place of swan.c%s",
        *makefile ? ", and the Makefile links it"
                  : ". If a build of your own compiles swan.c, link swan.o "
                    "instead");
}

/* swan init --update: an existing project's files, from the linked checkout or
 * the newest version installed. */
static void init_update(bool no_agents) {
    bool linked = is_file(in_root(".swan-local"));
    const char *library = own_library();
    /* Its swan.c may be gone already, for a Makefile of its own. */
    bool own = library || is_file(in_root("swan.h"));
    char *updated = fmt("%s", ""), *pin = NULL, *version = NULL;

    if (!linked && !is_file(in_root(".swan-version"))) {
        die("%s isn't a swan project yet. To set it up, run swan init without "
            "--update",
            pretty(project.root));
    }
    if (linked) {
        char *checkout = linked_path();
        if (!is_checkout(checkout)) {
            die("%s points at %s, which isn't a swan checkout",
                pretty(in_root(".swan-local")), pretty(checkout));
        }
        if (!build_dist(checkout, own ? "release-dist" : "dist")) {
            quit(1);
        }
        project.lib =
            fmt("%s/.build/%s", checkout, own ? "release-dist" : "dist");
    } else {
        project.lib = newest_version();
        if (!project.lib) {
            not_installed();
        }
        pin = read_pin();
        version = lib_info(project.lib, "version");
        if (!version_ge(version, pin)) {
            die("this project uses swan %s, and the newest installed is %s. "
                "Update "
                "swan first",
                pin, version);
        }
    }
    if (own) {
        update_library(&updated, library);
    }
    for (int i = 0; own && GPU_FILES[i]; i++) {
        update_library_file(&updated,
                            fmt("%s/templates/%s", project.lib, GPU_FILES[i]),
                            fmt("swan-gpu/%s", GPU_FILES[i]));
    }
    if (!no_agents) {
        update_file(&updated,
                    fmt("%s/templates/agents-%s.md", project.lib,
                        own ? "project" : "folder"),
                    "AGENTS.md");
    }
    update_file(&updated, fmt("%s/templates/clang-format", project.lib),
                ".clang-format");
    if (!linked && strcmp(pin, version)) {
        write_file(in_root(".swan-version"), fmt("%s\n", version));
        updated = fmt("%s .swan-version", updated);
    }
    if (*updated) {
        say("updated in %s:%s", pretty(project.root), updated);
    } else {
        say("%s is up to date", pretty(project.root));
    }
}

/* Setting up. */

static void created(struct init *init, const char *name) {
    init->created = fmt("%s %s", init->created, name);
}

/* AGENTS.md, a guide to swan's API for coding agents. An existing one is kept.
 */
static void add_agents_guide(struct init *init) {
    const char *source = fmt("%s/templates/agents-%s.md", project.lib,
                             init->own ? "project" : "folder");

    if (!project.lib || !is_file(source)) {
        return; /* a version from before the guide */
    }
    if (!exists(in_root("AGENTS.md"))) {
        write_file(in_root("AGENTS.md"), stamped(source, "AGENTS.md"));
        created(init, "AGENTS.md");
    } else if (outdated(source, "AGENTS.md")) {
        init->old = fmt("%s AGENTS.md", init->old);
    }
}

/* The style that applies in the project already, from it or a folder above, or
 * NULL. */
static const char *own_style(void) {
    static const char *const names[] = { ".clang-format", "_clang-format" };

    for (char *up = project.root;; up = dir_name(up)) {
        for (int i = 0; i < 2; i++) {
            char *style = fmt("%s/%s", strcmp(up, "/") ? up : "", names[i]);
            if (exists(style)) {
                return style;
            }
        }
        if (!strcmp(up, "/")) {
            return NULL;
        }
    }
}

/* .clang-format, swan's own style, which the starter and the examples are in. A
 * folder that has a style already, or gets one from a folder above, keeps it.
 */
static void add_format(struct init *init) {
    const char *source = fmt("%s/templates/clang-format", project.lib);
    const char *name = ".clang-format";

    if (!project.lib || !is_file(source)) {
        return; /* a version from before the style */
    }
    if (*stamp_of(in_root(name))) {
        if (outdated(source, name)) {
            init->old = fmt("%s %s", init->old, name);
        }
        return;
    }
    const char *style = own_style();
    if (!style) {
        write_file(in_root(name), stamped(source, name));
        created(init, name);
    } else if (!file_has(style, "sw_div")) {
        note("kept your code style in %s. For swan's blocks and shaders, give "
             "it "
             "the ForEachMacros, SpaceBeforeParens and "
             "WhitespaceSensitiveMacros "
             "lines of %s",
             pretty(style), pretty(source));
    }
}

static char *replaced(const char *line, const char *from, const char *to) {
    const char *at = strstr(line, from);

    return at ? fmt("%.*s%s%s", (int)(at - line), line, to, at + strlen(from))
              : fmt("%s", line);
}

/* The names of the examples the library ships. */
static char *example_names(void) {
    struct list files =
        names_in(fmt("%s/examples", project.lib ? project.lib : ""), ".c");

    for (int i = 0; i < files.count; i++) {
        files.at[i][strlen(files.at[i]) - 2] = 0;
    }
    return join(&files, " ");
}

/* NAME.c from the starter template or a shipped example, with its window named
 * NAME. */
static void add_ui(struct init *init, const char *name, bool example) {
    size_t good = strspn(name, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrst"
                               "uvwxyz0123456789_-");
    const char *lib = project.lib ? project.lib : "";
    const char *source = example ? fmt("%s/examples/%s.c", lib, name)
                                 : fmt("%s/templates/starter.c", lib);
    const char *old = example ? name : "starter", *file = fmt("%s.c", name);

    if (!*name || *name == '-' || name[good]) {
        die("%s can't be a UI name: use letters, digits, - and _", name);
    }
    if (example && !is_file(source)) {
        die("there's no example called %s. There are: %s", name,
            example_names());
    }
    if (exists(in_root(file))) {
        note("kept your existing %s", file);
        return;
    }
    const char *at = read_file(source, NULL);
    if (!at) {
        die("can't read %s; reinstall swan with make install", pretty(source));
    }
    struct list lines = { 0 };
    char *line;
    while ((line = next_line(&at))) {
        line = replaced(line, fmt(".name = \"%s\"", old),
                        fmt(".name = \"%s\"", name));
        add(&lines, replaced(line, fmt("swan run %s ", old),
                             fmt("swan run %s ", name)));
    }
    write_file(in_root(file), fmt("%s\n", join(&lines, "\n")));
    created(init, file);
}

/* A new --project's starter, from the same template as a folder's. */
static void add_main(struct init *init) {
    const char *lib = project.lib ? project.lib : "";
    const char *source = fmt("%s/templates/starter.c", lib);

    if (!is_file(source)) {
        die("%s has no templates/starter.c; reinstall swan with make install",
            pretty(lib));
    }
    copy_file(source, in_root("main.c"));
    created(init, "main.c");
}

static void set_up(struct init *init) {
    basics_check(init->gpu);
    if (!is_file(in_root(".swan-local")) &&
        !is_file(in_root(".swan-version"))) {
        const char *newest = newest_version();
        if (!newest) {
            not_installed();
        }
        write_file(in_root(".swan-version"),
                   fmt("%s\n", lib_info(newest, "version")));
        created(init, ".swan-version");
    }
    resolve_lib(true);
    if (init->own && project.linked) {
        /* The project takes the library along, so as releases have it. */
        if (!build_dist(project.linked, "release-dist")) {
            quit(1);
        }
        project.lib = fmt("%s/.build/release-dist", project.linked);
    }
    const char *version = project.lib ? lib_info(project.lib, "version") : "";
    if (!is_file(in_root(".swan-version"))) {
        write_file(in_root(".swan-version"), fmt("%s\n", version));
        created(init, ".swan-version");
    }

    /* A starter UI only in a folder without any yet, or the example asked for.
     */
    if (init->example) {
        add_ui(init, init->example, true);
    } else if (!root_uis().count && init->own) {
        add_main(init);
    } else if (!root_uis().count) {
        add_ui(init, starter_name(), false);
    }
    if (!init->no_agents) {
        add_agents_guide(init);
    }
    add_format(init);

    if (!is_file(in_root(".gitignore"))) {
        created(init, ".gitignore");
    }
    ignore(".build/");
    if (init->own) {
        init_own(init);
    } else {
        if (!is_file(in_root(".clangd"))) {
            write_file(in_root(".clangd"), fmt("%s\n", DEFAULT_CLANGD));
            created(init, ".clangd");
        }
        write_compile_db();
    }
}

static void report(const struct init *init) {
    struct list uis = root_uis();
    const char *first = uis.count ? ui_name(uis.at[0]) : "";

    if (*init->created) {
        say("created in %s:%s", pretty(project.root), init->created);
    } else {
        say("%s already has everything; nothing created", pretty(project.root));
    }
    if (*init->removed) {
        say("removed:%s", init->removed);
    }
    if (*init->old) {
        say("from another version of swan:%s. To bring them up to date: swan "
            "init "
            "--update",
            init->old);
    }
    if (project.linked) {
        say("using local swan at %s (%s)", pretty(project.linked),
            checkout_desc(project.linked));
    } else {
        say("using swan %s",
            project.lib ? lib_info(project.lib, "version") : "");
    }
    say("\nNext:");
    if (strcmp(project.root, working_dir())) {
        say("  cd %s", pretty(project.root));
    }
    if (init->own) {
        say("  make %s && ./%s", first, first);
        say("  make DEBUG=1              # debug builds with sanitizers");
        say("  Add new apps to APPS in the Makefile.");
    } else {
        say("  swan run %s --watch", first);
        say("  To add another app, save it as NAME.c in this folder.");
    }
}

static char *real_path(const char *dir) {
    char path[PATH_MAX];

    if (!realpath(dir, path)) {
        die("can't open %s: %s", dir, strerror(errno));
    }
    return fmt("%s", path);
}

void cmd_init(const struct list *args) {
    struct init init = { .created = "", .removed = "", .old = "" };
    const char *dir = "";
    bool update = false;

    for (int i = 0; i < args->count; i++) {
        const char *arg = args->at[i];
        if (!strcmp(arg, "--project")) {
            init.own = true;
        } else if (!strcmp(arg, "--gpu")) {
            init.gpu = true;
        } else if (!strcmp(arg, "--no-git")) {
            init.no_git = true;
        } else if (!strcmp(arg, "--no-agents")) {
            init.no_agents = true;
        } else if (!strcmp(arg, "--update")) {
            update = true;
        } else if (!strcmp(arg, "--example")) {
            if (!args->at[++i]) {
                die("--example needs a name, e.g. --example cpu");
            }
            init.example = *args->at[i] ? args->at[i] : NULL;
        } else if (!strcmp(arg, "-h") || !strcmp(arg, "--help")) {
            help("init");
            return;
        } else if (*arg == '-') {
            die("unknown option %s (see: swan help)", arg);
        } else if (*dir) {
            die("init takes one directory");
        } else {
            dir = arg;
        }
    }
    dir = *dir ? dir : ".";
    if (init.no_git && !init.own) {
        die("--no-git goes with --project");
    }
    if (init.gpu && !init.own) {
        die("--gpu goes with --project. Without --project, swan build adds GPU "
            "support to any app that uses SW_SHADER");
    }
    if (update) {
        if (init.example || init.own || init.gpu || init.no_git) {
            die("--update is for a project that is set up already, and only "
                "goes "
                "with --no-agents");
        }
        if (!is_dir(dir)) {
            die("%s isn't a directory", dir);
        }
        project.root = real_path(dir);
        init_update(init.no_agents);
        return;
    }
    make_dirs(dir);
    project.root = real_path(dir);
    set_up(&init);
    report(&init);
}
