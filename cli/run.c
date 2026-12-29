/* swan run, shot and build. */
#include "cli.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

struct run_args {
    bool watch;
    const char *sanitize; /* the last of the two flags, or NULL */
    const char *picture, *size;
    char *input; /* for the app in a picture, one per line */
    struct list files, app;
};

static struct run_args parse_run_args(const struct list *args) {
    struct run_args run = { .input = "" };
    bool shot = !strcmp(project.command, "shot");

    for (int i = 0; i < args->count; i++) {
        const char *arg = args->at[i], *value = args->at[i + 1];
        if (!strcmp(arg, "-w") || !strcmp(arg, "--watch")) {
            run.watch = true;
        } else if (!strcmp(arg, "--no-sanitize") ||
                   (!shot && !strcmp(arg, "--sanitize"))) {
            run.sanitize = arg;
        } else if (!strcmp(arg, "--size") || !strcmp(arg, "--type") ||
                   !strcmp(arg, "--key") || !strcmp(arg, "--click") ||
                   !strcmp(arg, "--hover")) {
            if (!shot) {
                die("%s is for swan shot", arg);
            }
            if (!value) {
                die("%s needs a value", arg);
            }
            if (!strcmp(arg, "--size")) {
                run.size = value;
            } else {
                run.input = fmt("%s%s %s\n", run.input, arg + 2, value);
            }
            i++;
        } else if (!strcmp(arg, "-o")) {
            if (!value) {
                die("-o needs a name");
            }
            if (shot) {
                run.picture = value;
            } else {
                project.name = value;
            }
            i++;
        } else if (!strcmp(arg, "--")) {
            while (++i < args->count) {
                add(&run.app, args->at[i]);
            }
        } else if (!strcmp(arg, "-h") || !strcmp(arg, "--help")) {
            help(project.command);
            quit(0);
        } else if (*arg == '-') {
            die("unknown option %s (see: swan help)", arg);
        } else if (*arg) {
            add(&run.files, arg);
        }
    }
    return run;
}

static void check_shot(const struct run_args *run) {
    const char *header = fmt("%s/swan.h", project.inc);

    if (run->watch) {
        die("shot doesn't support --watch");
    }
    if (!file_has(header, "SWAN_SHOT")) {
        die("this Swan library lacks screenshot support. Rebuild it from the "
            "current checkout.");
    }
    if ((run->size || *run->input) && !file_has(header, "SWAN_SHOT_SIZE")) {
        die("this Swan library can't do --size or input yet. Update it.");
    }
}

/* What was asked for here, or else in the environment. */
static void set_or_keep(const char *name, const char *value) {
    const char *before = getenv(name);

    setenv(name, value && *value ? value : before ? before : "", 1);
}

static void take_picture(const struct run_args *args, const char *app) {
    const char *picture = args->picture && *args->picture
                              ? args->picture
                              : fmt("%s.png", app_name());
    struct list command = { 0 };

    setenv("SWAN_SHOT", picture, 1);
    set_or_keep("SWAN_SHOT_SIZE", args->size);
    set_or_keep("SWAN_SHOT_INPUT", args->input);
    add(&command, app);
    add_list(&command, &args->app);
    int status = run(&command, RUN_SHOWN, NULL);
    if (status > 128) {
        error("the app crashed: %s", strsignal(status - 128));
    }
    if (status) {
        quit(status);
    }
    if (file_size(picture) <= 0) {
        die("the app didn't write %s", picture);
    }
    say("wrote %s", picture);
}

void cmd_run(const struct list *args) {
    struct run_args run = parse_run_args(args);
    bool shot = !strcmp(project.command, "shot");
    /* Sanitizers are most of the time that a compile takes, and with --watch
     * you wait for each one. */
    bool sanitize =
        run.sanitize ? !strcmp(run.sanitize, "--sanitize") : !run.watch;
    enum mode mode = shot       ? MODE_RELEASE
                     : sanitize ? MODE_DEBUG
                                : MODE_PLAIN_DEBUG;

    find_root();
    collect_sources(&run.files);
    resolve_lib(false);
    if (shot) {
        check_shot(&run);
    }
    if (run.watch) {
        watch_open(); /* before the build, to notice what is saved during it */
    }
    const char *app = in_root(fmt(".build/%s", app_name()));
    write_compile_db();
    bool hot = run.watch && hot_app();
    if (!hot && !compile(mode, app, NULL)) {
        quit(1);
    }
    if (shot) {
        take_picture(&run, app);
        return;
    }
    /* Keep the fault location and call stack without a full register dump.
     * Explicit sanitizer settings and SWAN_DEBUG=1 retain full diagnostics. */
    const char *debug = getenv("SWAN_DEBUG"), *asan = getenv("ASAN_OPTIONS");
    if (mode == MODE_DEBUG && !(debug && !strcmp(debug, "1")) &&
        !(asan && *asan)) {
        setenv("ASAN_OPTIONS",
               "dump_registers=0:stack_trace_format='  #%n %F %L'", 1);
    }
    if (run.watch) {
        watch(mode, hot, &run.app);
    }
    struct list command = { 0 };
    add(&command, app);
    add_list(&command, &run.app);
    become(&command);
}

/* Building. */

struct build_args parse_build_args(const struct list *args) {
    struct build_args build = { 0 };

    for (int i = 0; i < args->count; i++) {
        const char *arg = args->at[i];
        if (!strcmp(arg, "--release")) {
            build.debug = false;
        } else if (!strcmp(arg, "--debug")) {
            build.debug = true;
        } else if (!strcmp(arg, "-o")) {
            if (!args->at[++i]) {
                die("-o needs a name");
            }
            project.name = args->at[i];
        } else if (!strcmp(arg, "-h") || !strcmp(arg, "--help")) {
            help(project.command);
            quit(0);
        } else if (*arg == '-') {
            die("unknown option %s (see: swan help)", arg);
        } else if (*arg) {
            add(&build.files, arg);
        }
    }
    return build;
}

long size_kb(const char *path) {
    return (file_size(path) + 1023) / 1024;
}

/* Builds project.sources into one app next to them, and keeps it out of git.
 * swan run and swan install build their own copies in .build, so this one is
 * only ever what you asked for. */
static void build_one(bool debug) {
    const char *name = app_name(), *out = in_root(name);

    if (is_dir(out)) {
        die("can't build %s: %s is a directory. Name the app with -o", name,
            pretty(out));
    }
    if (!compile(debug ? MODE_DEBUG : MODE_RELEASE, out, NULL)) {
        quit(1);
    }
    ignore(fmt("/%s", name));
    say("built %s (%ld KB%s)", pretty(out), size_kb(out),
        debug ? "" : ", release");
}

void cmd_build(const struct list *args) {
    struct build_args build = parse_build_args(args);

    find_root();
    if (build.files.count) {
        collect_sources(&build.files);
    }
    resolve_lib(false);
    write_compile_db();
    if (build.files.count) {
        build_one(build.debug);
        return;
    }
    /* No names: every UI in the project, each its own app. */
    struct list uis = root_uis();
    if (!uis.count) {
        die("no UIs in %s. Add a .c file with a main function.",
            pretty(project.root));
    }
    if (project.name && *project.name && uis.count > 1) {
        const char *first = base_name(uis.at[0]);
        die("-o names one app, and %s has several UIs. Pick one, e.g.: swan "
            "build "
            "%.*s -o %s",
            pretty(project.root), (int)strlen(first) - 2, first, project.name);
    }
    for (int i = 0; i < uis.count; i++) {
        project.sources = (struct list){ 0 };
        add(&project.sources, uis.at[i]);
        build_one(build.debug);
    }
}
