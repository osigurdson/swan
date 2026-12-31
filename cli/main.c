/* swan: build and run swan apps without writing a Makefile. */
#include "cli.h"
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/prctl.h>

/* cli/build.sh gives the version; one built in the repo says dev. */
#ifndef SWAN_CLI_VERSION
#define SWAN_CLI_VERSION "dev"
#endif

/* clang-format off */
static const char USAGE[] =
    "Build and run small Wayland apps in plain C.\n"
    "\n"
    "Usage:\n"
    "  swan [command]\n"
    "\n"
    "Available Commands:\n"
    "  agent       Look up Swan's calls, and test what an app shows, for coding agents\n"
    "  build       Compile one app or every app in the project\n"
    "  doctor      Check build tools and dependencies\n"
    "  help        Show help for a command\n"
    "  init        Set up a new or existing project\n"
    "  install     Add, update, remove and list apps in ~/.local/bin\n"
    "  path        Print the directory containing the active headers\n"
    "  run         Build and run an app\n"
    "  version     Show CLI and library versions\n"
    "\n"
    "Flags:\n"
    "  -h, --help      Show help for swan\n"
    "  -V, --version   Show CLI and library versions\n"
    "\n"
    "Use \"swan [command] --help\" for more information about a command.\n";

#define INPUT_FLAGS                                                            \
    "      --type TEXT      Type. Input is done in the order given\n"            \
    "      --key NAME       Press a key, such as enter or ctrl+z\n"              \
    "      --click WHERE    Click on some text or at a place, such as 40,120\n"  \
    "      --hover WHERE    Move the mouse there\n"                              \
    "      --wait SECONDS   Let time pass, at once: timers are called when due,\n" \
    "                       and sw_now_ms and sw_time go on\n" \
    "      --sleep SECONDS  The same, but the computer sleeps: timers come late\n" \
    "      --tasks hold     From here, leave tasks running: a thread waits at its\n" \
    "                       first sw_thread_show, the rest goes on with --wait\n" \
    "      --tasks run      Let them finish, as they do otherwise\n" \
    "      --size WxH       Set the window size, such as 760x440\n"              \
    "      --theme NAME     Use a theme, such as light\n"                        \
    "      --scale N        Draw N pixels for each logical one, from 1 to 8\n"   \
    "      --ticks N        Run the app's timers N times, before any input\n"     \
    "      --time SECONDS   Show it after that long, with its steps done"

/* Help is independent of the project, installed versions and build tools. */
static const struct help {
    const char *command, *description, *args, *examples, *flags;
} HELP[] = {
    { "init",
      "Set up a project in DIR or the current directory. Swan pins the library\n"
      "version, configures your editor and adds a starter if there are no apps.\n"
      "Existing apps are kept. In a project that is set up already, it only adds what is\n"
      "missing, and --update brings the files that swan wrote up to date. One that you\n"
      "have edited is kept, with the new one beside it.",
      " [DIR] [flags]",
      "  swan init panels\n"
      "  swan init stats --example monitor\n"
      "  swan init myapp --project\n"
      "  swan init myapp --project --gpu\n"
      "  swan init --update",
      "      --example NAME   Start with a bundled example: form, list, search,\n"
      "                       dashboard, monitor, cpu, battery or blink\n"
      "      --gpu            Include the shader build files with --project\n"
      "      --no-agents      Skip creating AGENTS.md\n"
      "      --no-git         Skip Git setup with --project\n"
      "      --project        Include the library and a standalone Makefile\n"
      "      --update         Update the version, AGENTS.md, .clang-format and the\n"
      "                       library of a --project folder" },
    { "run",
      "Build a debug copy and run it. NAME can include the .c extension.\n"
      "Omit NAME for a single app. Pass arguments to the app after --.",
      " [NAME] [more.c...] [flags] [-- app args...]",
      "  swan run\n"
      "  swan run bar --watch\n"
      "  swan run bar helpers.c -- --compact",
      "      --no-sanitize    Disable sanitizers in the debug build\n"
      "      --sanitize       Enable them with --watch, which leaves them out to\n"
      "                       build faster\n"
      "  -o NAME              Set the executable name\n"
      "  -w, --watch          Hot reload with fresh state, otherwise restart" },
    { "agent",
      "Look up Swan's calls, and see and test what an app shows, without Wayland or a\n"
      "window. For coding agents, and as good for scripts and CI.\n"
      "\n"
      "  check       Do some input and check what is shown. Fails if it is wrong,\n"
      "              or if something doesn't fit\n"
      "  explore     Try clicks, keys, timers and tasks in every order, to find\n"
      "              crashes and what breaks the app's rules\n"
      "  docs        Look up topics, calls and styles, or search them\n"
      "  inspect     List the controls and texts, with their state and place\n"
      "  shot        Save a PNG",
      " <check|docs|explore|inspect|shot> [flags]",
      "  swan agent docs layout\n"
      "  swan agent inspect search --type cal\n"
      "  swan agent check search --type cal --key enter --expect label:Calgary\n"
      "  swan agent shot search --type cal",
      "" },
    { "agent check",
      "Use an app and check what it shows. Everything is done in the order given.\n"
      "It also fails if something doesn't fit, at the start, at each check and at the\n"
      "end, and for what the sanitizers find. It prints nothing if all is well.\n"
      "\n"
      "TEXT is what a control or label says, all of it. A role before it, as in\n"
      "button:OK, asks for that kind; inspect prints them. WHERE is a TEXT or a\n"
      "place in logical pixels, such as 40,120.\n"
      "There is no clipboard, so sw_copy returns false.\n"
      "\n"
      "Settings aren't saved, nor are yours read. SWAN_PREFS_FILE=FILE before the\n"
      "command reads them from there: lines such as volume = 40 or tab = \"Done\".",
      " [NAME] [more.c...] [flags] [-- app args...]",
      "  swan agent check\n"
      "  swan agent check search --type cal --expect button:Calgary \\\n"
      "      --absent button:Banff --key enter --expect label:Calgary\n"
      "  swan agent check timer --click Start --wait 3 --expect 24:57\n"
      "  swan agent check find --tasks hold --click Find --click Cancel \\\n"
      "      --expect Cancelled",
      "      --expect TEXT    This is in sight\n"
      "      --absent TEXT    This isn't there, nor scrolled out of sight\n"
      "      --expect-enabled TEXT\n"
      "                       This is in sight, and not disabled\n"
      INPUT_FLAGS },
    { "agent docs",
      "Look things up in the headers of the Swan version that the project uses. With\n"
      "nothing to look up, it says how Swan works and lists the topics. A TOPIC lists\n"
      "its calls, with a sentence on each. A NAME, such as sw_btn or sw_s.gap, has all\n"
      "about it. Other words are searched for.",
      " [TOPIC|NAME|WORDS...]",
      "  swan agent docs\n"
      "  swan agent docs controls\n"
      "  swan agent docs sw_input sw_s.debounce\n"
      "  swan agent docs save preferences\n"
      "  swan agent docs icons battery wifi",
      "" },
    { "agent explore",
      "Try what a user could do, in every order: click the controls, type, press the\n"
      "app's shortcuts, let time pass, and let tasks finish or not. It reports crashes,\n"
      "what the sanitizers find, what doesn't fit, and what breaks the app's rules,\n"
      "with the fewest steps that lead there, as flags for swan agent check.\n"
      "\n"
      "The rules are a function in the app, .rules of its sw_app, that says what is\n"
      "wrong with the state, if anything: see swan agent docs sw_app. It can't tell\n"
      "what is wrong only because of what came before, so check that with check.\n"
      "\n"
      "It really clicks. Leave out what deletes files or sends something, with --skip.",
      " [NAME] [more.c...] [flags] [-- app args...]",
      "  swan agent explore timer\n"
      "  swan agent explore find --try 1000 --try x --for 20\n"
      "  swan agent explore mail --skip Send",
      "      --for SECONDS    Stop after that long, 5 if not given\n"
      "      --try TEXT       Type this in text fields, instead of a few numbers and\n"
      "                       words. Give it again for more\n"
      "      --skip TEXT      Don't click what says this, or press this shortcut\n"
      INPUT_FLAGS },
    { "agent inspect",
      "List the controls and texts that an app shows, a line for each: its role,\n"
      "what it says, its state, x,y and size in logical pixels, and the line of the\n"
      "app that made it. For a text that is the line of the div around it. Input is\n"
      "done first.",
      " [NAME] [more.c...] [flags] [-- app args...]",
      "  swan agent inspect search\n"
      "  swan agent inspect search --type cal --key enter",
      INPUT_FLAGS },
    { "agent shot",
      "Render an app to NAME.png in the current directory. Omit NAME for a single\n"
      "app. Input is done first. It warns about anything too big for its place.",
      " [NAME] [more.c...] [flags] [-- app args...]",
      "  swan agent shot monitor\n"
      "  swan agent shot bar -o preview.png\n"
      "  swan agent shot search --size 600x400 --theme light --click Banff\n"
      "  swan agent shot cpu --scale 2 --ticks 10",
      "  -o FILE              Set the output PNG path\n"
      INPUT_FLAGS },
    { "build",
      "Build a release executable next to its source. With no NAME, build\n"
      "every app in the project. Additional .c files link into the named app.",
      " [NAME [more.c...]] [flags]",
      "  swan build\n"
      "  swan build bar --debug\n"
      "  swan build bar helpers.c -o panel",
      "      --debug          Build with debug symbols and sanitizers\n"
      "  -o NAME              Set the executable name for a single app\n"
      "      --release        Optimise and strip the executable (default)" },
    { "install",
      "Add, update, remove and list apps in ~/.local/bin. add builds a\n"
      "release executable, installs the app icon and adds an app menu entry. The icon\n"
      "is NAME.svg next to the source, or a swan logo. An app that docks, such as a\n"
      "bar, stays out of the menu. update does the same for an app that is installed\n"
      "already. rm removes an app with its icon and entry, and only the files swan\n"
      "wrote. It keeps the settings that the app saved, unless you add --purge. ls\n"
      "lists the installed apps.",
      " <add|update|rm|ls> [flags]",
      "  swan install add clock\n"
      "  swan install add bar -o panel\n"
      "  swan install update clock\n"
      "  swan install rm clock\n"
      "  swan install ls",
      "  -o NAME              With add and update, the installed executable name\n"
      "      --purge          With rm, remove the app settings too" },
    { "doctor",
      "Check the tools and dependencies needed to build Swan apps.",
      " [flags]",
      "",
      "" },
    { "path",
      "Print the directory containing the Swan headers used by this project.",
      " [flags]",
      "",
      "" },
    { "version",
      "Show the CLI version, the project library and installed versions.",
      " [flags]",
      "",
      "" },
    { "help",
      "Show the command list or detailed help for one command.",
      " [command] [flags]",
      "  swan help\n"
      "  swan help run",
      "" },
};
/* clang-format on */

static void usage(void) {
    fputs(USAGE, stdout);
}

void help(const char *command) {
    const struct help *page = NULL;

    for (size_t i = 0; i < sizeof HELP / sizeof *HELP; i++) {
        if (!strcmp(HELP[i].command, command)) {
            page = &HELP[i];
        }
    }
    if (!page) {
        die("unknown command: %s (see: swan help)", command);
    }
    printf("%s\n\nUsage:\n  swan %s%s\n", page->description, command,
           page->args);
    if (*page->examples) {
        printf("\nExamples:\n%s\n", page->examples);
    }
    printf("\nFlags:\n  -h, --help           Show help for %s\n", command);
    if (*page->flags) {
        printf("%s\n", page->flags);
    }
}

static void cmd_path(void) {
    find_root();
    resolve_lib(true);
    printf("%s\n", project.inc);
}

static void cmd_version(void) {
    printf("swan CLI %s\n", SWAN_CLI_VERSION);
    find_root();
    if (is_file(in_root(".swan-local"))) {
        const char *linked = linked_path();
        printf("library: local swan at %s (%s)\n", pretty(linked),
               checkout_desc(linked));
    } else if (is_file(in_root(".swan-version"))) {
        const char *pin = read_pin(), *found = compatible_version(pin);
        found = found ? found : newest_version();
        if (found) {
            printf("library: pins swan %s, uses %s\n", pin,
                   lib_info(found, "version"));
        } else {
            printf("library: pins swan %s, and swan isn't installed\n", pin);
        }
    }
    struct versions all = installed_versions();
    for (int i = 0; i < all.count; i++) {
        printf("installed: swan %s (%s) in %s\n", all.at[i].number,
               lib_info(all.at[i].folder, "commit"), pretty(all.at[i].folder));
    }
}

/* swan _prepare DIR: what the installers run, so that the wait for the compiler
 * is part of the install and not of the first build. Never fails: installing
 * needs no compiler. Does nothing for a version that this user's builds
 * wouldn't find. */
static void cmd_prepare(const char *folder) {
    struct versions all = installed_versions();
    bool found = false;

    prctl(PR_SET_PDEATHSIG, SIGTERM); /* a stopped install stops this too */
    for (int i = 0; i < all.count; i++) {
        found = found || (folder && !strcmp(all.at[i].folder, folder));
    }
    if (found && !prepare(folder)) {
        say("couldn't compile it yet, so the first build will. To see what is "
            "missing: swan doctor");
    }
}

int main(int argc, char **argv) {
    const char *command = argc > 1 && *argv[1] ? argv[1] : "help";
    const char *first = argc > 2 ? argv[2] : "";
    struct list args = { 0 };
    bool asks = !strcmp(first, "-h") || !strcmp(first, "--help");

    colors_init();
    for (int i = 2; i < argc; i++) {
        add(&args, argv[i]);
    }
    project.command = command;
    if (!strcmp(command, "-h") || !strcmp(command, "--help") ||
        (!strcmp(command, "help") && !*first)) {
        usage();
        return 0;
    }
    if (!strcmp(command, "help")) {
        help(asks ? "help" : argc > 3 ? fmt("%s %s", first, argv[3]) : first);
        return 0;
    }
    if (!strcmp(command, "shot")) {
        die("swan shot is now swan agent shot, with the same flags");
    }
    if (!strcmp(command, "agent")) {
        if (asks || !*first) {
            help(command);
            return 0;
        }
        project.tool = !strcmp(first, "shot")      ? TOOL_SHOT
                       : !strcmp(first, "inspect") ? TOOL_INSPECT
                       : !strcmp(first, "check")   ? TOOL_CHECK
                       : !strcmp(first, "explore") ? TOOL_EXPLORE
                       : !strcmp(first, "docs")    ? TOOL_DOCS
                                                   : TOOL_NONE;
        if (!project.tool) {
            die("unknown command: agent %s (see: swan help agent)", first);
        }
        project.command = fmt("agent %s", first);
        args = (struct list){ 0 };
        for (int i = 3; i < argc; i++) {
            add(&args, argv[i]);
        }
    }
    /* Commands without an option parser must also honour help before doing
     * work. */
    if (asks && (!strcmp(command, "doctor") || !strcmp(command, "path") ||
                 !strcmp(command, "version"))) {
        help(command);
        return 0;
    }

    places_init();
    signals_open();
    if (!strcmp(command, "init")) {
        cmd_init(&args);
    } else if (project.tool == TOOL_DOCS) {
        cmd_docs(&args);
    } else if (!strcmp(command, "run") || project.tool) {
        cmd_run(&args);
    } else if (!strcmp(command, "build")) {
        cmd_build(&args);
    } else if (!strcmp(command, "install")) {
        cmd_install(&args);
    } else if (!strcmp(command, "doctor")) {
        cmd_doctor();
    } else if (!strcmp(command, "path")) {
        cmd_path();
    } else if (!strcmp(command, "version") || !strcmp(command, "--version") ||
               !strcmp(command, "-V")) {
        cmd_version();
    } else if (!strcmp(command, "_prepare")) {
        cmd_prepare(args.count ? args.at[0] : NULL);
    } else {
        die("unknown command: %s (see: swan help)", command);
    }
    quit(0);
}
