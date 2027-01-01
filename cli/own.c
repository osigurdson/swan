/* swan init --project: a folder that builds with make alone, without the swan
 * command. */
#include "cli.h"
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

/* The Makefile that a project gets. */
/* clang-format off */
/* The library is compiled, for one kind of processor and for glibc, so the
 * first make looks whether it fits, by linking all of it. The rule is the same
 * in name as the one of older projects, which compiled swan.c. */
#define LIBRARY_RULE \
    "# It is compiled already, for one kind of processor and glibc. So see whether it fits.\n" \
    "$(SWAN_OBJ): swan.o\n" \
    "\t@mkdir -p $(@D)\n" \
    "\t@$(PKG_CONFIG) --exists wayland-client xkbcommon || \\\n" \
    "\t\t{ echo \"libwayland-client or libxkbcommon is missing, or its headers\" >&2; exit 1; }\n" \
    "\t@echo 'int main(void) { return 0; }' >.build/fits.c\n" \
    "\t@$(CC) $(CFLAGS) -c -o .build/fits.o .build/fits.c\n" \
    "\t@[ \"$$(od -An -tx1 -j18 -N2 swan.o)\" = \"$$(od -An -tx1 -j18 -N2 .build/fits.o)\" ] || \\\n" \
    "\t\t{ echo \"swan.o is for another kind of processor than $(CC) compiles for.\" \\\n" \
    "\t\t\"To get the one for this computer, install swan and run: swan init --update\" >&2; exit 1; }\n" \
    "\t@$(CC) $(CFLAGS) -o .build/fits .build/fits.o swan.o $$($(PKG_CONFIG) --libs wayland-client xkbcommon) \\\n" \
    "\t\t-lm -ldl -pthread $(LDFLAGS) >.build/fits.log 2>&1 || \\\n" \
    "\t\t{ echo \"swan.o doesn't fit this system. It needs glibc, and not one much older than swan.o.\" \\\n" \
    "\t\t\"What the linker said is in .build/fits.log. To use a swan that is compiled here, run\" \\\n" \
    "\t\t\"make install in a clone of https://github.com/osigurdson/swan, and then here: swan init --update\" >&2; exit 1; }\n" \
    "\t@cp swan.o $@\n"

static const char MAKEFILE_TOP[] =
    "# Builds the apps listed in APPS. Made by `swan init --project`: the swan\n"
    "# library is swan.o and its headers, so this needs only a C compiler, make,\n"
    "# pkg-config, libwayland-client and libxkbcommon.\n"
    "#\n"
    "#   make             every app, optimised and stripped\n"
    "#   make NAME        one app\n"
    "#   make DEBUG=1     debug builds with AddressSanitizer and UBSan\n"
    "#   make install     copy the apps to BINDIR (~/.local/bin)\n"
    "#\n"
    "# Add a new app's name to APPS.\n"
    "\n"
    "OBJCOPY ?= objcopy\n"
    "PKG_CONFIG ?= pkg-config\n"
    "BINDIR ?= $(HOME)/.local/bin\n"
    "\n";
static const char MAKEFILE_APPS[] =
    "# An app is built from NAME.c, or from NAME_MAIN if set, plus NAME_SOURCES,\n"
    "# with the pkg-config packages in NAME_PKGS. Keep extra files out of APPS,\n"
    "# for example in a subfolder:\n"
    "#   NAME_SOURCES := lib/icons.c\n"
    "#   NAME_PKGS := libpulse-simple\n";
/* After the APPS and what each needs. In two, as C compilers promise only 4095
 * characters in one string. */
static const char MAKEFILE_FLAGS[] =
    "\n"
    "# The swan library: swan.o and its headers.\n"
    "DEPS_LIBS := $(shell $(PKG_CONFIG) --libs wayland-client xkbcommon) -lm -Wl,--gc-sections\n"
    "SWAN_OBJ := .build/swan.o\n"
    "SWAN_LIB := $(SWAN_OBJ)\n"
    "\n"
    "# The apps: optimised and stripped, or with sanitizers when DEBUG is set.\n"
    "ifdef DEBUG\n"
    "APP_CFLAGS := -std=c11 -O0 -g -Wall -Wextra -fsanitize=address,undefined -fno-omit-frame-pointer\n"
    "# Input for screenshots, and warnings about them.\n"
    "APP_CFLAGS += -Dsw_run=sw_run_shot\n"
    "else\n"
    "APP_CFLAGS := -std=c11 -O2 -Wall -Wextra -ffunction-sections -fdata-sections -fno-asynchronous-unwind-tables -s\n"
    "# Without the tables for tracing a crash, which debug builds need.\n"
    "SWAN_LIB := .build/swan-release.o\n"
    "# Compact pointer tables, where glibc (2.36) and the linker have them.\n"
    "RELR := -Wl,-z,pack-relative-relocs\n"
    "DEPS_LIBS += $(shell mkdir -p .build; \\\n"
    "\tprintf '\\043include <features.h>\\n\\043if !__GLIBC_PREREQ(2, 36)\\n\\043error\\n\\043endif\\nint main(void) { return 0; }\\n' | \\\n"
    "\t$(CC) $(CFLAGS) $(RELR) -Wl,--fatal-warnings -x c -o .build/relr - $(LDFLAGS) 2>/dev/null && echo '$(RELR)'; rm -f .build/relr)\n"
    "endif\n"
    "# Changes when APP_CFLAGS do, so switching DEBUG rebuilds the apps.\n"
    "APP_FLAGS_FILE := .build/app-flags\n"
    "\n";
static const char MAKEFILE_RULES[] =
    "all: $(APPS)\n"
    "\n"
    LIBRARY_RULE
    "\n"
    ".build/swan-release.o: $(SWAN_OBJ)\n"
    "\t$(OBJCOPY) -g -R .eh_frame -R .rela.eh_frame $< $@\n"
    "\n"
    "$(APP_FLAGS_FILE): FORCE\n"
    "\t@mkdir -p $(@D)\n"
    "\t@echo '$(APP_CFLAGS)' | cmp -s - $@ || echo '$(APP_CFLAGS)' > $@\n"
    "\n"
    "pkg_cflags = $(if $($(1)_PKGS),$(shell $(PKG_CONFIG) --cflags $($(1)_PKGS)))\n"
    "pkg_libs = $(if $($(1)_PKGS),$(shell $(PKG_CONFIG) --libs $($(1)_PKGS)))\n"
    "\n"
    "# The files in the SW_IMAGE lines of an app, so that it changes with them.\n"
    "pictures = $(wildcard $(shell sed -n 's/.*SW_IMAGE *([^,]*, *\"\\([^\"]*\\)\" *).*/\\1/p' $(or $($(1)_MAIN),$(1).c) $($(1)_SOURCES) 2>/dev/null))\n"
    "\n"
    ".SECONDEXPANSION:\n"
    "$(APPS): %: $$(or $$($$*_MAIN),$$*.c) $$($$*_SOURCES) $$(call pictures,$$*) $(wildcard *.h) $(SWAN_LIB) $(APP_FLAGS_FILE)\n"
    "\t$(CC) $(APP_CFLAGS) $(CFLAGS) $(call pkg_cflags,$*) -o $@ $< $($*_SOURCES) \\\n"
    "\t\t$(SWAN_LIB) $(DEPS_LIBS) $(call pkg_libs,$*) $(LDFLAGS)\n"
    "\n"
    "install: $(APPS)\n"
    "\tinstall -d $(BINDIR)\n"
    "\tinstall -m755 $(APPS) $(BINDIR)\n"
    "\n"
    "clean:\n"
    "\trm -f $(SWAN_OBJ) .build/swan-release.o $(APP_FLAGS_FILE) $(APPS)\n"
    "\n"
    ".PHONY: all install clean FORCE\n"
    "\n"
    "# Shaders. To add them to this project: swan init --project --gpu\n"
    "-include swan-gpu/gpu.mk\n";
/* clang-format on */

const char *const GPU_FILES[] = { "gpu.mk",
                                  "shaders.py",
                                  "colors.slang",
                                  "shader-runtime.c",
                                  "shader-runtime.h",
                                  "shader-present.h",
                                  NULL };

const char *const LIBRARY_FILES[][2] = {
    { "swan.h", "swan.h" },
    { "swan-system.h", "swan-system.h" },
    { "swan-icons.h", "swan-icons.h" },
    { "swan-licenses.txt", "licenses/swan-licenses.txt" },
    /* The last, as with it a project counts as moved over from swan.c. */
    { "swan.o", "lib/swan.o" },
    { NULL, NULL },
};

static void created(struct init *init, const char *name) {
    init->created = fmt("%s %s", init->created, name);
}

static void write_makefile(const struct list *uis) {
    char *apps = fmt("%s", "");

    for (int i = 0; i < uis->count; i++) {
        const char *name = ui_name(uis->at[i]), *file = base_name(uis->at[i]);
        struct list source = { 0 };
        if (strcmp(file, fmt("%s.c", name))) {
            apps = fmt("%s%s_MAIN := %s\n", apps, name, file);
        }
        add(&source, uis->at[i]);
        struct list packages = source_packages(&source);
        if (packages.count) {
            apps = fmt("%s%s_PKGS := %s\n", apps, name, join(&packages, " "));
        }
    }
    write_file(in_root("Makefile"),
               fmt("%sAPPS := %s\n\n%s%s%s%s", MAKEFILE_TOP, ui_names(uis),
                   MAKEFILE_APPS, apps, MAKEFILE_FLAGS, MAKEFILE_RULES));
}

static bool has_makefile(void) {
    return exists(in_root("Makefile")) || exists(in_root("makefile")) ||
           exists(in_root("GNUmakefile"));
}

static bool makefile_has(const char *text) {
    return file_has(in_root("Makefile"), text) ||
           file_has(in_root("makefile"), text) ||
           file_has(in_root("GNUmakefile"), text);
}

/* The shader build: swan-gpu/, whose runtime has to match the project's swan.h.
 */
static void add_gpu(struct init *init) {
    char *folder = in_root("swan-gpu"), *temp = in_root("swan-gpu.new");

    if (exists(folder)) {
        note("kept your existing swan-gpu folder (to update it: swan init "
             "--update)");
    } else {
        if (!project.lib) {
            not_installed();
        }
        if (!is_file(fmt("%s/templates/gpu.mk", project.lib))) {
            die("%s has no GPU support; update swan", pretty(project.lib));
        }
        if (!same_files(fmt("%s/swan.h", project.lib), in_root("swan.h"))) {
            die("this project's swan.h is from another version of swan, and "
                "the "
                "GPU files must match it. Run swan init --update first");
        }
        remove_tree(temp);
        make_dirs(temp);
        for (int i = 0; GPU_FILES[i]; i++) {
            copy_file(fmt("%s/templates/%s", project.lib, GPU_FILES[i]),
                      fmt("%s/%s", temp, GPU_FILES[i]));
        }
        move_file(temp, folder);
        created(init, "swan-gpu/");
    }
    if (!makefile_has("swan-gpu/gpu.mk")) {
        warn("your Makefile doesn't build shaders yet. Add this as its last "
             "line: -include swan-gpu/gpu.mk");
    }
}

static void add_library(struct init *init) {
    const char *lib = project.lib ? project.lib : "";

    if (own_library() || exists(in_root("swan.h")) ||
        exists(in_root("swan-system.h"))) {
        note("kept your existing swan library files (to update them: swan init "
             "--update)");
        return;
    }
    if (!is_file(fmt("%s/lib/swan.o", lib)) ||
        !is_file(fmt("%s/swan.h", lib))) {
        die("%s has no compiled library; install swan again", pretty(lib));
    }
    for (int i = 0; LIBRARY_FILES[i][0]; i++) {
        copy_file(fmt("%s/%s", lib, LIBRARY_FILES[i][1]),
                  in_root(LIBRARY_FILES[i][0]));
        created(init, LIBRARY_FILES[i][0]);
    }
}

/* clangd reads compile_flags.txt when it finds no compile_commands.json. */
static void add_compile_flags(void) {
    struct list files = names_in(project.root, ".c"), sources = { 0 };
    struct list packages, flags = { 0 };
    char *text;

    for (int i = 0; i < files.count; i++) {
        add(&sources, in_root(files.at[i]));
    }
    add_each(&flags, "-std=c11", "-Wall", "-Wextra", NULL);
    packages = source_packages(&sources);
    if (packages.count && package_flags("--cflags", &packages, &text)) {
        add_words(&flags, text);
    }
    write_file(in_root("compile_flags.txt"), fmt("%s\n", join(&flags, "\n")));
}

/* A git repository, as cargo new makes one: only when git is installed and the
 * folder isn't already inside a repository (a dotfiles repo, say), and with no
 * commit. */
static void add_git(struct init *init) {
    struct list inside = { 0 }, top = { 0 }, make = { 0 };
    char *folder;

    if (!have("git")) {
        note("git isn't installed, so no repository was made");
        return;
    }
    add_each(&inside, "git", "-C", project.root, "rev-parse",
             "--is-inside-work-tree", NULL);
    if (run(&inside, RUN_BOTH, NULL) == 0) {
        add_each(&top, "git", "-C", project.root, "rev-parse",
                 "--show-toplevel", NULL);
        run(&top, RUN_OUTPUT, &folder);
        note("already in a git repository: %s", pretty(no_end(folder)));
        return;
    }
    add_each(&make, "git", "init", "-q", project.root, NULL);
    if (run(&make, RUN_SHOWN, NULL)) {
        quit(1);
    }
    created(init, ".git/");
}

/* Without the lines from the one that starts with this, up to the next that
 * isn't part of its recipe. NULL if it isn't there. */
static char *without_rule(const char *text, const char *start,
                          const char *new) {
    const char *at = strstr(text, start), *end = at;

    if (!at || (at > text && at[-1] != '\n')) {
        return NULL;
    }
    do {
        end += strcspn(end, "\n");
        end += *end == '\n';
    } while (*end == '\t');
    return fmt("%.*s%s%s", (int)(at - text), text, new, end);
}

/* The Makefile of a project from before swan came compiled, with the rule that
 * compiled swan.c changed into the one for swan.o, and the rest as it was. NULL
 * if it compiles swan.c in another way. "" if there is none that does. */
char *moved_makefile(void) {
    static const char *const words[][2] = {
        { "# library is swan.c and its headers,",
          "# library is swan.o and its headers," },
        { "# The swan library: swan.c and its headers, compiled once.",
          "# The swan library: swan.o and its headers." },
    };
    char *text = read_file(in_root("Makefile"), NULL);

    if (!makefile_has("swan.c")) {
        return "";
    }
    text =
        text ? without_rule(text, "$(SWAN_OBJ): swan.c", LIBRARY_RULE) : NULL;
    if (!text || !strstr(text, "SWAN_OBJ := .build/swan.o\n")) {
        return NULL;
    }
    for (int i = 0; i < 2; i++) {
        const char *at = strstr(text, words[i][0]);
        if (at) {
            text = fmt("%.*s%s%s", (int)(at - text), text, words[i][1],
                       at + strlen(words[i][0]));
        }
    }
    char *less = without_rule(text, "SWAN_CFLAGS := ", "");
    if (less && !strstr(less, "SWAN_CFLAGS)")) {
        text = less;
    }
    less = without_rule(text, "DEPS_CFLAGS := ", "");
    if (less && !strstr(less, "DEPS_CFLAGS)")) {
        text = less;
    }
    return text;
}

/* Keeps anything already there, so running it again only fills in what is
 * missing;
 * --update updates the library. */
void init_own(struct init *init) {
    struct list uis = root_uis();

    add_library(init);
    if (has_makefile()) {
        note("kept your existing Makefile");
    } else {
        write_makefile(&uis);
        created(init, "Makefile");
    }
    /* Formatting every file must leave swan's own alone: --gpu compares swan.h.
     */
    if (!exists(in_root(".clang-format-ignore"))) {
        write_file(in_root(".clang-format-ignore"),
                   "# Swan's own files, not yours to format.\nswan.h\n"
                   "swan-system.h\nswan-icons.h\nswan-gpu/*\n");
        created(init, ".clang-format-ignore");
    }
    if (init->gpu) {
        add_gpu(init);
    } else if (!is_dir(in_root("swan-gpu")) && uses_gpu(true)) {
        warn("an app here uses SW_SHADER, which make can't build without the "
             "GPU "
             "files. Add them with: swan init --project --gpu");
    }
    if (!exists(in_root("compile_flags.txt"))) {
        add_compile_flags();
        created(init, "compile_flags.txt");
    }
    /* swan's own .clangd would point clangd at swan run's build. */
    char *clangd = read_file(in_root(".clangd"), NULL);
    if (clangd && !strcmp(no_end(clangd), DEFAULT_CLANGD)) {
        unlink(in_root(".clangd"));
        unlink(in_root(".build/compile_commands.json"));
        init->removed = fmt("%s .clangd", init->removed);
    }
    for (int i = 0; i < uis.count; i++) {
        ignore(fmt("/%s", ui_name(uis.at[i])));
    }
    /* People often tell git to ignore *.o everywhere. */
    if (is_file(in_root("swan.o"))) {
        ignore("!/swan.o");
    }
    if (!init->no_git) {
        add_git(init);
    }
}
