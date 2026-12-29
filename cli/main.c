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
    "  build       Compile one app or every app in the project\n"
    "  doctor      Check build tools and dependencies\n"
    "  help        Show help for a command\n"
    "  init        Set up a new or existing project\n"
    "  install     Add, update, remove and list apps in ~/.local/bin\n"
    "  path        Print the directory containing the active headers\n"
    "  run         Build and run an app\n"
    "  shot        Save a PNG without opening a window\n"
    "  version     Show CLI and library versions\n"
    "\n"
    "Flags:\n"
    "  -h, --help      Show help for swan\n"
    "  -V, --version   Show CLI and library versions\n"
    "\n"
    "Use \"swan [command] --help\" for more information about a command.\n";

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
      "      --example NAME   Start with a bundled example\n"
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
    { "shot",
      "Render an app to NAME.png in the current directory without Wayland.\n"
      "Omit NAME for a single app. It warns about anything too big for its place.\n"
      "Set SWAN_SHOT_SCALE for higher resolution\n"
      "SWAN_SHOT_TICKS to run its timers several times before drawing, or\n"
      "SWAN_SHOT_TIME to show it after that many seconds.",
      " [NAME] [more.c...] [flags] [-- app args...]",
      "  swan shot monitor\n"
      "  swan shot bar -o preview.png\n"
      "  swan shot search --size 600x400 --click Banff\n"
      "  swan shot search --type cal --key enter\n"
      "  SWAN_SHOT_SCALE=2 SWAN_SHOT_TICKS=10 swan shot cpu",
      "  -o FILE              Set the output PNG path\n"
      "      --size WxH       Set the window size, such as 760x440\n"
      "      --type TEXT      Type first. Input flags are done in the order given\n"
      "      --key NAME       Press a key first, such as enter or ctrl+z\n"
      "      --click WHERE    Click first, on some text or at a place, such as 40,120\n"
      "      --hover WHERE    Move the mouse there first" },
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
        help(asks ? "help" : first);
        return 0;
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
    } else if (!strcmp(command, "run") || !strcmp(command, "shot")) {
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
