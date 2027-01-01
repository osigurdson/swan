/* The project folder, and which version of swan it uses.
 *
 * A version is MAJOR.MINOR.PATCH, and its series is MAJOR.MINOR. A pin in
 * .swan-version means that version or a later one in the same series: 0.1.0
 * accepts 0.1.3 but not 0.2.0. make install keeps one version per series, in
 * share/swan/0.1. A project whose pin nothing installed accepts uses the
 * newest, with a warning. */
#include "cli.h"
#include <ctype.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

struct places places;
struct project project;

/* Installed versions: the user's first, then the system's. The cache is safe to
 * delete. */
void places_init(void) {
    const char *home = getenv("HOME"), *data = getenv("XDG_DATA_HOME");
    const char *cache = getenv("XDG_CACHE_HOME");
    const char *config = getenv("XDG_CONFIG_HOME");

    if (!home) {
        die("HOME isn't set");
    }
    places.data =
        data && *data ? fmt("%s", data) : fmt("%s/.local/share", home);
    places.cache =
        cache && *cache ? fmt("%s/swan", cache) : fmt("%s/.cache/swan", home);
    places.bin = fmt("%s/.local/bin", home);
    /* Installed apps keep their settings in NAME/NAME.toml here:
     * src/core/keep.c has the same rule. */
    places.prefs =
        config && *config == '/' ? fmt("%s", config) : fmt("%s/.config", home);
    places.icons = fmt("%s/icons/hicolor/scalable/apps", places.data);
    places.apps = fmt("%s/applications", places.data);
}

/* The folder's real path. */
char *working_dir(void) {
    char path[PATH_MAX];

    if (!getcwd(path, sizeof path)) {
        die("the current folder is gone");
    }
    return fmt("%s", path);
}

/* The path that the user came by, through any links. */
static char *shown_dir(void) {
    const char *path = getenv("PWD");
    struct stat a, b;

    if (path && *path == '/' && !strstr(path, "/./") && !strstr(path, "/../") &&
        !ends(path, "/.") && !ends(path, "/..") && stat(path, &a) == 0 &&
        stat(".", &b) == 0 && a.st_dev == b.st_dev && a.st_ino == b.st_ino) {
        return fmt("%s", path);
    }
    return working_dir();
}

/* The nearest folder, from here up, that has .swan-version or .swan-local.
 * Otherwise the current one. */
void find_root(void) {
    char *here = shown_dir();

    for (char *dir = here;; dir = dir_name(dir)) {
        if (is_file(fmt("%s/.swan-version", dir)) ||
            is_file(fmt("%s/.swan-local", dir))) {
            project.root = dir;
            return;
        }
        if (!strcmp(dir, "/")) {
            break;
        }
    }
    project.root = here;
}

char *in_root(const char *name) {
    return fmt("%s/%s", project.root, name);
}

char *lib_info(const char *lib, const char *key) {
    const char *at = read_file(fmt("%s/VERSION", lib), NULL);
    char *line;

    while ((line = next_line(&at))) {
        size_t len = strlen(key);
        if (!strncmp(line, key, len) && line[len] == '=') {
            return line + len + 1;
        }
    }
    return fmt("%s", "");
}

bool is_checkout(const char *path) {
    return is_file(fmt("%s/include/swan.h", path)) &&
           is_file(fmt("%s/Makefile", path));
}

/* A relative path in .swan-local is relative to the project, so a project
 * inside a swan checkout, like its examples, can commit its link. */
char *linked_path(void) {
    char *text = read_file(in_root(".swan-local"), NULL);
    char real[PATH_MAX];

    if (!text) {
        die("can't read %s", pretty(in_root(".swan-local")));
    }
    no_end(text);
    if (*text == '/') {
        return text;
    }
    char *path = in_root(text);
    return is_dir(path) && realpath(path, real) ? fmt("%s", real) : path;
}

/* Quiet unless it fails. One at a time, as two makes in one folder break each
 * other. */
bool build_dist(const char *checkout) {
    struct list args = { 0 };
    char *out;

    mkdir(fmt("%s/.build", checkout), 0777);
    int lock = lock_take(fmt("%s/.build/dist.lock", checkout));
    add_each(&args, "make", "-s", "--no-print-directory", "-C", checkout,
             "dist", NULL);
    int status = run(&args, RUN_BOTH, &out);
    lock_drop(lock);
    if (status) {
        say("%s", no_end(out));
        error("building swan in %s failed", pretty(checkout));
    }
    return !status;
}

/* A checkout's commit, and whether it has uncommitted changes. */
char *checkout_desc(const char *path) {
    struct list head = { 0 }, status = { 0 };
    char *commit, *changes;

    add_each(&head, "git", "-C", path, "rev-parse", "--short", "HEAD", NULL);
    if (run(&head, RUN_OUTPUT, &commit)) {
        return "not a git checkout";
    }
    add_each(&status, "git", "-C", path, "status", "--porcelain",
             "--untracked-files=no", NULL);
    run(&status, RUN_OUTPUT, &changes);
    return fmt("%s%s", no_end(commit), *no_end(changes) ? ", dirty" : "");
}

/* Versions. */

/* Numbers by value and the rest by character, as sort -V. */
static int compare_versions(const char *a, const char *b) {
    while (*a || *b) {
        while ((*a && !isdigit((unsigned char)*a)) ||
               (*b && !isdigit((unsigned char)*b))) {
            int x = isdigit((unsigned char)*a) ? 0 : (unsigned char)*a;
            int y = isdigit((unsigned char)*b) ? 0 : (unsigned char)*b;
            if (x != y) {
                return x - y;
            }
            a++;
            b++;
        }
        a += strspn(a, "0");
        b += strspn(b, "0");
        size_t x = strspn(a, "0123456789"), y = strspn(b, "0123456789");
        int order = x == y ? strncmp(a, b, x) : x < y ? -1 : 1;
        if (order) {
            return order;
        }
        a += x;
        b += y;
    }
    return 0;
}

bool version_ge(const char *a, const char *b) {
    return compare_versions(a, b) >= 0;
}

static int newest_first(const void *a, const void *b) {
    const struct version *x = a, *y = b;

    return compare_versions(y->number, x->number);
}

/* Those of one share/swan. When two folders hold the same version, the first
 * wins. */
static void versions_in(struct versions *all, const char *dir) {
    struct list folders = names_in(dir, "");

    for (int i = 0; i < folders.count; i++) {
        char *folder = fmt("%s/%s", dir, folders.at[i]);
        char *number = lib_info(folder, "version");
        bool seen = !*number;
        for (int k = 0; k < all->count; k++) {
            seen = seen || !strcmp(all->at[k].number, number);
        }
        if (seen) {
            continue;
        }
        struct version *at = mem_new((size_t)(all->count + 1) * sizeof *at);
        if (all->count) {
            memcpy(at, all->at, (size_t)all->count * sizeof *at);
        }
        at[all->count++] = (struct version){ number, folder };
        all->at = at;
    }
}

struct versions installed_versions(void) {
    struct versions all = { 0 };
    const char *dirs = getenv("XDG_DATA_DIRS");

    versions_in(&all, fmt("%s/swan", places.data));
    if (!dirs || !*dirs) {
        dirs = "/usr/local/share:/usr/share";
    }
    while (*dirs) {
        size_t len = strcspn(dirs, ":");
        if (len) {
            versions_in(&all, fmt("%.*s/swan", (int)len, dirs));
        }
        dirs += len + (dirs[len] == ':');
    }
    if (all.count) {
        qsort(all.at, (size_t)all.count, sizeof *all.at, newest_first);
    }
    return all;
}

char *newest_version(void) {
    struct versions all = installed_versions();

    return all.count ? all.at[0].folder : NULL;
}

static char *series(const char *version) {
    const char *dot = strrchr(version, '.');

    return dot ? text_copy(version, (size_t)(dot - version))
               : fmt("%s", version);
}

/* The newest that a pin accepts, or NULL. */
char *compatible_version(const char *pin) {
    struct versions all = installed_versions();

    for (int i = 0; i < all.count; i++) {
        if (!strcmp(series(all.at[i].number), series(pin)) &&
            version_ge(all.at[i].number, pin)) {
            return all.at[i].folder;
        }
    }
    return NULL;
}

noreturn void not_installed(void) {
    die("swan isn't installed. In a clone of the swan repo, run: make install");
}

char *read_pin(void) {
    const char *text = read_file(in_root(".swan-version"), NULL);

    return text ? no_space(text) : fmt("%s", "");
}

/* The library. */

bool own_library(void) {
    return is_file(in_root("swan.c")) && is_file(in_root("swan.h"));
}

/* A project's own swan.c is often the one that is installed, which is compiled
 * already. */
static bool is_installed(void) {
    return project.lib && is_file(fmt("%s/lib/swan.o", project.lib)) &&
           same_files(in_root("swan.c"), fmt("%s/swan.c", project.lib)) &&
           same_files(in_root("swan.h"), fmt("%s/swan.h", project.lib));
}

/* Compiles a project's own swan.c, when it has changed. Not where its Makefile
 * does, as the host needs more of one from 0.1.7 or before. */
bool build_project_swan(void) {
    struct list packages = { 0 }, args = { 0 };
    const char *source = in_root("swan.c");
    char *flags, *log;

    if (!project.own) {
        return true;
    }
    if (is_installed()) {
        project.archive = fmt("%s/lib/swan.o", project.lib);
        return true;
    }
    project.archive = in_root(".build/library.o");
    if (is_file(project.archive) && !newer(source, project.archive) &&
        !newer(in_root("swan.h"), project.archive) &&
        !newer(in_root("swan-system.h"), project.archive)) {
        return true;
    }
    note("compiling this project's swan.c ...");
    add_each(&packages, "wayland-client", "xkbcommon", NULL);
    if (!package_flags("--cflags", &packages, &flags)) {
        say("%s", no_end(flags));
        error("pkg-config can't find libwayland-client or libxkbcommon. Run: "
              "swan doctor");
        return false;
    }
    make_dirs(in_root(".build"));
    char *object = fmt("%s.%d", project.archive, getpid());
    temp_add(object);
    add_compiler(&args);
    add_words(&args, "-std=c11 -O2 -g -fPIC -ffunction-sections "
                     "-fdata-sections -Wall -Wextra -DSWAN_BACKDROP");
    add_words(&args, flags);
    add_each(&args, "-c", "-o", object, source, NULL);
    bool built = run(&args, RUN_BOTH, &log) == 0;
    if (built) {
        move_file(object, project.archive);
    } else {
        unlink(object);
        show(log);
        error("%s didn't build with %s. Check: swan doctor", pretty(source),
              compiler());
    }
    temp_done(object);
    return built;
}

/* Fills in the project's library: its own first, then a linked checkout,
 * then the installed version it pins. */
void resolve_lib(bool quiet) {
    const char *root = project.root;

    project.linked = NULL;
    project.own = own_library();
    if (project.own) {
        project.inc = project.root;
        /* The installed version still provides starters and examples. */
        project.lib = newest_version();
        if (!build_project_swan()) {
            quit(1);
        }
        if (!quiet) {
            note("using this project's swan.c");
        }
        return;
    }
    if (is_file(in_root(".swan-local"))) {
        char *linked = linked_path();
        if (!is_checkout(linked)) {
            die("%s points at %s, which isn't a swan checkout. Correct the "
                "path in "
                ".swan-local or remove it to use the pinned version.",
                pretty(in_root(".swan-local")), pretty(linked));
        }
        if (!have("make")) {
            die("make isn't installed, and building the linked checkout needs "
                "it. "
                "Run: swan doctor");
        }
        if (!build_dist(linked)) {
            quit(1);
        }
        project.linked = linked;
        project.lib = fmt("%s/.build/dist", linked);
        project.inc = project.lib;
        project.archive = fmt("%s/lib/swan.o", project.lib);
        if (!quiet) {
            note("using local swan at %s (%s)", pretty(linked),
                 checkout_desc(linked));
        }
        return;
    }
    if (!is_file(in_root(".swan-version"))) {
        die("%s isn't a swan project yet. Run swan init here: it sets up your "
            "editor "
            "and pins a version",
            pretty(root));
    }
    char *pin = read_pin();
    project.lib = compatible_version(pin);
    if (!project.lib) {
        project.lib = newest_version();
        if (!project.lib) {
            not_installed();
        }
        if (!quiet) {
            warn("this project pins swan %s; using swan %s, the newest "
                 "installed",
                 pin, lib_info(project.lib, "version"));
        }
    }
    project.inc = project.lib;
    project.archive = fmt("%s/lib/swan.o", project.lib);
    if (!is_file(project.archive)) {
        die("swan %s in %s has no compiled library: it is from before swan "
            "came with one. Install it again, or update this project to the "
            "newest version installed with: swan init --update",
            lib_info(project.lib, "version"), pretty(project.lib));
    }
}

/* The apps. A project folder holds any number of UIs, one .c file each. */

/* Named relative to the folder when that is where swan runs, so compiler
 * messages say bar.c and not a long path. */
struct list root_uis(void) {
    struct list names = names_in(project.root, ".c"), uis = { 0 };
    bool here = !strcmp(project.root, working_dir());

    for (int i = 0; i < names.count; i++) {
        /* swan.c is the library, not a UI. */
        if (strcmp(names.at[i], "swan.c") && is_file(in_root(names.at[i]))) {
            add(&uis, here ? names.at[i] : in_root(names.at[i]));
        }
    }
    return uis;
}

/* The folder's name, as cargo new does, if it makes a good file and app name.
 */
const char *starter_name(void) {
    const char *name = base_name(project.root);
    size_t good = strspn(name, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrst"
                               "uvwxyz0123456789_-");

    return *name && *name != '-' && !name[good] ? name : "starter";
}

/* The app a UI file builds: its name, except main.c, which is named after the
 * project folder, as swan init --project sets up. */
const char *ui_name(const char *source) {
    const char *file = base_name(source);
    size_t len = strlen(file);

    if (!strcmp(file, "main.c") || !strcmp(file, "main")) {
        return starter_name();
    }
    return text_copy(file, len > 2 && ends(file, ".c") ? len - 2 : len);
}

const char *app_name(void) {
    return project.name && *project.name ? project.name
                                         : ui_name(project.sources.at[0]);
}

char *ui_names(const struct list *uis) {
    struct list names = { 0 };

    for (int i = 0; i < uis->count; i++) {
        add(&names, ui_name(uis->at[i]));
    }
    return join(&names, " ");
}

/* NAME means NAME.c, here or in the project folder. */
static const char *find_source(const char *name) {
    if (ends(name, ".c")) {
        return name;
    }
    if (strchr(name, '.')) {
        die("%s isn't a .c file", name);
    }
    char *here = fmt("%s.c", name);
    if (is_file(here)) {
        return here;
    }
    if (is_file(in_root(here))) {
        return in_root(here);
    }
    if (!strcmp(name, starter_name()) && is_file(in_root("main.c"))) {
        return in_root("main.c");
    }
    return here;
}

/* The first is the UI and names the app; others are linked in with it. With no
 * names, the project's one UI. */
void collect_sources(const struct list *names) {
    struct list uis;

    project.sources = (struct list){ 0 };
    if (!names->count) {
        uis = root_uis();
        if (!uis.count) {
            die("no UIs in %s. Add a .c file with a main function.",
                pretty(project.root));
        }
        if (uis.count > 1) {
            const char *first = base_name(uis.at[0]);
            die("%s has several UIs: %s. Pick one, e.g.: swan %s %.*s",
                pretty(project.root), ui_names(&uis), project.command,
                (int)strlen(first) - 2, first);
        }
        project.sources = uis;
        return;
    }
    for (int i = 0; i < names->count; i++) {
        const char *source = find_source(names->at[i]);
        if (!is_file(source)) {
            uis = root_uis();
            die("%s doesn't exist.%s%s", source,
                uis.count ? " The UIs here are: " : "", ui_names(&uis));
        }
        add(&project.sources, source);
    }
}

void ignore(const char *line) {
    char *path = in_root(".gitignore"), *entry;
    const char *text = read_file(path, NULL), *at = text;

    while ((entry = next_line(&at))) {
        if (!strcmp(entry, line)) {
            return;
        }
    }
    bool open_line = text && *text && !ends(text, "\n");
    append_file(path, fmt("%s%s\n", open_line ? "\n" : "", line));
}
