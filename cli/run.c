/* swan run, agent and build. */
#include "cli.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

struct run_args {
    bool watch;
    const char *sanitize; /* the last of the two flags, or NULL */
    const char *picture;
    const char *seconds; /* to explore for */
    char *input;         /* what swan agent does, one per line */
    struct list files, app;
};

/* The flags that swan agent has, and what they are for the app: a line of
 * SWAN_SHOT_INPUT, or a variable. */
static const struct {
    const char *flag, *line, *variable;
    bool checks;
} TOOL_FLAGS[] = {
    { "--type", "type", NULL, false },
    { "--key", "key", NULL, false },
    { "--click", "click", NULL, false },
    { "--hover", "hover", NULL, false },
    { "--wait", "wait", NULL, false },
    { "--sleep", "sleep", NULL, false },
    { "--tasks", "tasks", NULL, false },
    { "--try", "try", NULL, false },
    { "--skip", "skip", NULL, false },
    { "--expect", "expect", NULL, true },
    { "--absent", "absent", NULL, true },
    { "--expect-enabled", "enabled", NULL, true },
    { "--size", NULL, "SWAN_SHOT_SIZE", false },
    { "--theme", NULL, "SWAN_THEME", false },
    { "--scale", NULL, "SWAN_SHOT_SCALE", false },
    { "--ticks", NULL, "SWAN_SHOT_TICKS", false },
    { "--time", NULL, "SWAN_SHOT_TIME", false },
};

/* Whether arg is one of those, with its value. */
static bool tool_flag(struct run_args *run, const char *arg,
                      const char *value) {
    size_t i = 0, count = sizeof TOOL_FLAGS / sizeof *TOOL_FLAGS;

    while (i < count && strcmp(arg, TOOL_FLAGS[i].flag)) {
        i++;
    }
    if (i == count) {
        return false;
    }
    if (!project.tool) {
        die("%s is for swan agent", arg);
    }
    if ((!strcmp(arg, "--try") || !strcmp(arg, "--skip")) &&
        project.tool != TOOL_EXPLORE) {
        die("%s is for swan agent explore", arg);
    }
    if (TOOL_FLAGS[i].checks && project.tool != TOOL_CHECK) {
        die("%s is for swan agent check", arg);
    }
    bool nothing = value && !*value && !strcmp(arg, "--type");
    if (nothing) {
        return true; /* an empty field */
    }
    if (!value || !*value) {
        die("%s needs a value", arg);
    }
    if (TOOL_FLAGS[i].variable) {
        setenv(TOOL_FLAGS[i].variable, value, 1);
        return true;
    }
    if (strchr(value, '\n')) {
        die("%s takes one line", arg);
    }
    run->input = fmt("%s%s %s\n%s", run->input, TOOL_FLAGS[i].line, value,
                     TOOL_FLAGS[i].checks ? "layout\n" : "");
    return true;
}

static struct run_args parse_run_args(const struct list *args) {
    struct run_args run = { .input = "" };

    if (project.tool == TOOL_CHECK) {
        run.input = "layout\n";
    }
    for (int i = 0; i < args->count; i++) {
        const char *arg = args->at[i], *value = args->at[i + 1];
        const char *equals = starts(arg, "--") ? strchr(arg, '=') : NULL;
        if (equals && tool_flag(&run, fmt("%.*s", (int)(equals - arg), arg),
                                equals + 1)) {
            continue;
        }
        if (!strcmp(arg, "-w") || !strcmp(arg, "--watch")) {
            run.watch = true;
        } else if (!project.tool && (!strcmp(arg, "--no-sanitize") ||
                                     !strcmp(arg, "--sanitize"))) {
            run.sanitize = arg;
        } else if (project.tool == TOOL_EXPLORE && !strcmp(arg, "--for")) {
            if (!value || atof(value) <= 0) {
                die("--for needs a number of seconds");
            }
            run.seconds = value;
            i++;
        } else if (tool_flag(&run, arg, value)) {
            i++;
        } else if (!strcmp(arg, "-o")) {
            if (!value) {
                die("-o needs a name");
            }
            if (project.tool == TOOL_SHOT) {
                run.picture = value;
            } else if (project.tool) {
                die("-o is for swan agent shot");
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
            die("unknown option %s (see: swan help %s)", arg, project.command);
        } else if (*arg) {
            add(&run.files, arg);
        }
    }
    if (project.tool == TOOL_EXPLORE) {
        run.input =
            fmt("%sexplore %s\n", run.input, run.seconds ? run.seconds : "5");
    }
    return run;
}

static void check_tool(const struct run_args *run) {
    if (run->watch) {
        die("swan %s doesn't support --watch", project.command);
    }
    if (!file_has(fmt("%s/swan.h", project.inc), "SWAN_SHOT_RESULT")) {
        die("this Swan library is too old for swan %s. Update it, with swan "
            "init --update",
            project.command);
    }
}

/* Keep the fault location and call stack without a full register dump.
 * Explicit sanitizer settings and SWAN_DEBUG=1 retain full diagnostics. */
static void shorten_reports(void) {
    const char *debug = getenv("SWAN_DEBUG"), *asan = getenv("ASAN_OPTIONS");

    if (!(debug && !strcmp(debug, "1")) && !(asan && *asan)) {
        setenv("ASAN_OPTIONS",
               "dump_registers=0:stack_trace_format='  #%n %F %L'", 1);
    }
}

/* What the library wrote while the app ran. */
struct result {
    bool done, failed, warned;
    const char *at; /* the last step that began, or NULL */
    struct list items;
};

static struct result read_result(const char *path) {
    struct result result = { 0 };
    const char *at = read_file(path, NULL);
    char *line;

    while (at && (line = next_line(&at))) {
        if (starts(line, "item ")) {
            add(&result.items, line + 5);
        } else if (starts(line, "at ")) {
            result.at = line + 3;
        }
        result.failed |= !strcmp(line, "failed");
        result.warned |= !strcmp(line, "warned");
        result.done |= !strcmp(line, "done");
    }
    return result;
}

/* Runs the app without a window. Its exit status doesn't say whether that
 * worked: it may quit by itself, or return something else from main. */
static void use_tool(const struct run_args *args, const char *app) {
    const char *picture = args->picture && *args->picture
                              ? args->picture
                              : fmt("%s.png", app_name());
    const char *report = in_root(fmt(".build/result.%d.new", getpid()));
    /* Beside it and then moved there, so that an old one isn't taken for the
     * new. Anything else, such as a pipe, is written to directly. */
    bool shot = project.tool == TOOL_SHOT;
    bool replace = shot && (!exists(picture) || is_file(picture));
    const char *out = !shot     ? "/dev/null"
                      : replace ? fmt("%s.%d.new", picture, getpid())
                                : picture;
    struct list command = { 0 };

    if (project.tool != TOOL_SHOT) {
        shorten_reports();
    }
    write_file(report, "");
    temp_add(report);
    if (replace) {
        temp_add(out);
    }
    setenv("SWAN_SHOT", out, 1);
    setenv("SWAN_SHOT_RESULT", report, 1);
    if (*args->input) {
        setenv("SWAN_SHOT_INPUT", args->input, 1);
    }
    add(&command, app);
    add_list(&command, &args->app);
    int status = run(&command, shot ? RUN_SHOWN : RUN_ASIDE, NULL);
    struct result result = read_result(report);
    const char *when = result.at ? fmt("at %s", result.at) : "at its start";

    if (status > 128) {
        error("the app crashed %s: %s", when, strsignal(status - 128));
    } else if (!result.done && !result.failed && !status) {
        error("the app quit %s, so there is nothing to show", when);
    } else if (!result.done && !result.failed) {
        error("the app failed %s", when);
    } else if (result.done && status) {
        error("the app ended with status %d", status);
    }
    if (!result.done || status) {
        if (replace && exists(picture)) {
            say("%s is from an earlier run", picture);
        }
        quit(status ? status : 1);
    }
    if (project.tool == TOOL_INSPECT) {
        for (int i = 0; i < result.items.count; i++) {
            printf("%s\n", result.items.at[i]);
        }
    } else if (project.tool == TOOL_CHECK && result.warned) {
        quit(1);
    } else if (shot) {
        if (replace && file_size(out) <= 0) {
            die("the app didn't write %s", picture);
        }
        if (replace) {
            move_file(out, picture);
            temp_done(out);
        }
        say("wrote %s", picture);
    }
}

void cmd_run(const struct list *args) {
    struct run_args run = parse_run_args(args);
    /* Sanitizers are most of the time that a compile takes, and with --watch
     * you wait for each one. */
    bool sanitize =
        run.sanitize ? !strcmp(run.sanitize, "--sanitize") : !run.watch;
    enum mode mode = project.tool == TOOL_SHOT ? MODE_RELEASE
                     : sanitize                ? MODE_DEBUG
                                               : MODE_PLAIN_DEBUG;

    find_root();
    collect_sources(&run.files);
    resolve_lib(project.tool && project.tool != TOOL_SHOT);
    if (project.tool) {
        check_tool(&run);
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
    if (project.tool) {
        use_tool(&run, app);
        return;
    }
    if (mode == MODE_DEBUG) {
        shorten_reports();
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
