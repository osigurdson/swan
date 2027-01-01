/* The compiled library: whether it fits this computer, and the host that holds
 * the window for swan run --watch. Swan comes compiled, so the host is all that
 * is made here: linked once per user, with all of the library. That is also the
 * test of whether the library fits, so the installers do it. */
#include "cli.h"
#include <ctype.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

/* Old ones go when there are more: a linked checkout makes one for each change
 * to the library. */
enum { KEPT = 8 };

/* Whether it fits. */

enum fit {
    FITS,
    UNFIT,
    NO_TOOLS, /* there is no compiler or package to tell with */
};

static const char *const processors[][2] = {
    { "62", "x86_64" },
    { "183", "aarch64" },
};

/* The kind of processor that an object file is for, or NULL. */
static const char *processor_of(const char *object) {
    size_t len;
    const unsigned char *data = (void *)read_file(object, &len);

    if (!data || len < 20 || memcmp(data, "\177ELF", 4)) {
        return NULL;
    }
    /* e_machine, in the byte order that the file says. */
    const char *number = fmt("%d", data[5] == 2 ? data[18] << 8 | data[19]
                                                : data[19] << 8 | data[18]);
    for (size_t i = 0; i < sizeof processors / sizeof *processors; i++) {
        if (!strcmp(processors[i][0], number)) {
            return processors[i][1];
        }
    }
    return fmt("another processor (ELF machine %s)", number);
}

/* "glibc 2.31", or what stands for another C library. */
static const char *c_library(bool *glibc) {
    struct list args = { 0 };
    char *out, *line, *last = NULL;

    add_compiler(&args);
    add_each(&args, "-E", "-P", "-x", "c", "-", NULL);
    *glibc = false;
    if (run_with(&args, "#include <limits.h>\n__GLIBC__.__GLIBC_MINOR__\n",
                 RUN_OUTPUT, &out)) {
        return "an unknown C library";
    }
    for (const char *at = out; (line = next_line(&at));) {
        last = *no_space(line) ? no_space(line) : last;
    }
    if (!last || !isdigit((unsigned char)*last)) {
        return "another C library, such as musl";
    }
    *glibc = true;
    return fmt("glibc %s", last);
}

/* Without a compiler, the system itself says enough to know that installing one
 * won't help. */
static enum fit without_tools(char **why) {
    const char *needs = project.own ? "" : lib_info(project.lib, "glibc");
    struct list ask = { 0 };
    char *out;

    add_each(&ask, "getconf", "GNU_LIBC_VERSION", NULL);
    bool glibc = !run(&ask, RUN_OUTPUT, &out) && !strncmp(out, "glibc ", 6);
    const char *found = glibc ? fmt("glibc %s", no_space(out + 6))
                              : "another C library, such as musl";
    if (!*needs || (glibc ? version_ge(no_space(out + 6), needs)
                          : !is_file(fmt("/lib/ld-musl-%s.so.1",
                                         processor_of(project.archive))))) {
        return NO_TOOLS;
    }
    *why = fmt("it needs glibc %s or later, and this computer has %s", needs,
               found);
    return UNFIT;
}

/* The names that the linker misses, without those of Wayland's libraries. */
static struct list missing_names(const char *log) {
    static const char mark[] = "undefined reference to `";
    struct list names = { 0 };

    while (log && (log = strstr(log, mark))) {
        log += sizeof mark - 1;
        const char *name = text_copy(log, strcspn(log, "'\n"));
        if (!has(&names, name)) {
            add(&names, name);
        }
    }
    return names;
}

/* Links all of the library into a program that does nothing. *why is what is
 * wrong, in words. */
static enum fit library_fit(char **why) {
    char folder[] = "/tmp/swan-fit.XXXXXX", *libs, *log;
    struct list object = { 0 }, link = { 0 }, packages = { 0 };
    const char *ours = processor_of(project.archive);

    if (!ours) {
        *why = fmt("%s isn't a library", pretty(project.archive));
        return UNFIT;
    }
    add_each(&packages, "wayland-client", "xkbcommon", NULL);
    if (!package_flags("--libs", &packages, &libs) || !mkdtemp(folder)) {
        return without_tools(why);
    }
    const char *probe = fmt("%s/probe.o", folder);
    add_compiler(&object);
    add_each(&object, "-x", "c", "-c", "-o", probe, "-", NULL);
    add_compiler(&link);
    add_each(&link, "-o", fmt("%s/probe", folder), probe, project.archive,
             NULL);
    add_words(&link, libs);
    add_each(&link, "-lm", "-ldl", "-pthread", NULL);
    enum fit fit = FITS;
    if (run_with(&object, "int main(void) { return 0; }\n", RUN_BOTH, NULL)) {
        fit = without_tools(why);
    } else {
        const char *theirs = processor_of(probe);
        if (theirs && strcmp(ours, theirs)) {
            *why = fmt("it is for %s, and %s here compiles for %s", ours,
                       compiler(), theirs);
            fit = UNFIT;
        } else if (run(&link, RUN_BOTH, &log)) {
            bool glibc;
            const char *needs =
                project.own ? "" : lib_info(project.lib, "glibc");
            const char *found = c_library(&glibc);
            struct list names = missing_names(log);
            *why = *needs ? fmt("it needs glibc %s or later, and this computer "
                                "has %s",
                                needs, found)
                          : fmt("it was compiled on a system that differs too "
                                "much from this one, which has %s",
                                found);
            /* As new a glibc, so it is something else. */
            if (glibc && *needs && version_ge(strchr(found, ' ') + 1, needs)) {
                *why = fmt("%s here can't link it", compiler());
            }
            if (names.count) {
                int more = names.count - 3;
                names.count = more > 0 ? 3 : names.count;
                *why =
                    fmt("%s.\n  Missing here: %s%s", *why, join(&names, ", "),
                        more > 0 ? fmt(" and %d more", more) : "");
            }
            fit = UNFIT;
        }
    }
    remove_tree(folder);
    return fit;
}

/* If the library doesn't fit, says so, and what to do. */
bool explain_library(void) {
    char *why = NULL;

    if (library_fit(&why) != UNFIT) {
        return false;
    }
    if (project.own) {
        error("this project's %s doesn't fit this computer: %s.",
              base_name(project.archive), why);
        say("  To replace it with that of the swan installed here:\n"
            "    swan init --update");
    } else {
        error("the compiled swan library doesn't fit this computer: %s.", why);
        say("  To compile swan on this computer instead:\n"
            "    git clone https://github.com/osigurdson/swan\n"
            "    make -C swan install");
    }
    return true;
}

/* The host. */

/* What a host is made of is in its name. */
static uint64_t hash_text(const char *text) {
    uint64_t hash = 14695981039346656037u;

    for (; *text; text++) {
        hash = (hash ^ (unsigned char)*text) * 1099511628211u;
    }
    return hash;
}

static char *file_key(const char *path) {
    size_t len;
    const char *data = read_file(path, &len);

    return data ? fmt("%u %zu\n", checksum(data, len), len) : fmt("%s", "-\n");
}

static char *watch_folder_path(void) {
    return fmt("%s/watch", places.cache);
}

static const char *or_empty(const char *s) {
    return s ? s : "";
}

static char *host_source(void) {
    return fmt("%s/templates/hot-host.c", project.lib);
}

static char *host_path(bool sanitize, bool args) {
    char *key =
        fmt("%s\n%s%s%s%s%d %d\n%s\n%s\n", compiler_version(),
            file_key(project.archive), file_key(fmt("%s/swan.h", project.inc)),
            file_key(host_source()),
            file_key(fmt("%s/templates/swan-host.h", project.lib)), sanitize,
            args, or_empty(getenv("CFLAGS")), or_empty(getenv("LDFLAGS")));

    return fmt("%s/host-%016llx", watch_folder_path(),
               (unsigned long long)hash_text(key));
}

/* Removes all but the last used of the files that start with this. */
static void drop_old(const char *start) {
    struct list names = names_in(watch_folder_path(), "");

    for (;;) {
        const char *oldest = NULL;
        int count = 0;
        for (int i = 0; i < names.count; i++) {
            const char *path = fmt("%s/%s", watch_folder_path(), names.at[i]);
            if (!starts(names.at[i], start) || !is_file(path)) {
                continue;
            }
            count++;
            if (!oldest || newer(oldest, path)) {
                oldest = path;
            }
        }
        if (count <= KEPT || unlink(oldest) < 0) {
            return;
        }
    }
}

/* Whether it is there. If so, it counts as used now. */
static bool cached(const char *path) {
    return is_file(path) && (utimensat(AT_FDCWD, path, NULL, 0), true);
}

static bool compile_host(bool sanitize, bool takes_args, const char *out) {
    struct list args = { 0 }, wayland = { 0 };
    char *libs, *log;

    add_each(&wayland, "wayland-client", "xkbcommon", NULL);
    if (!package_flags("--libs", &wayland, &libs)) {
        say("%s", no_end(libs));
        return false;
    }
    add_compiler(&args);
    add_words(&args, DEBUG_CFLAGS);
    if (takes_args) {
        add(&args, "-DSWAN_HOT_ARGS");
    }
    if (sanitize) {
        add_words(&args, SANITIZE);
    }
    add_words(&args, getenv("CFLAGS"));
    /* It exports the complete API, for calls that later modules introduce. */
    add_each(&args, fmt("-I%s", project.inc), "-rdynamic", "-o", out,
             host_source(), project.archive, NULL);
    add_words(&args, libs);
    add_each(&args, "-lm", "-ldl", "-pthread", NULL);
    add_words(&args, getenv("LDFLAGS"));
    int status = run(&args, RUN_BOTH, &log);
    if (!status || !explain_library()) {
        show(log);
    }
    return !status;
}

/* The program that holds the window while modules come and go, for apps whose
 * main takes arguments or doesn't. NULL if it doesn't compile. */
char *watch_host(bool sanitize, bool args) {
    char *path = host_path(sanitize, args);

    if (cached(path)) {
        return path;
    }
    make_dirs(watch_folder_path());
    /* Two swans at once each link it, and the last one wins. */
    char *temp = fmt("%s/.%d.host", watch_folder_path(), getpid());
    temp_add(temp);
    bool built = compile_host(sanitize, args, temp);
    if (built) {
        move_file(temp, path);
        drop_old("host-");
    }
    temp_done(temp);
    return built ? path : NULL;
}

/* What the installers and swan doctor do with a version: links the two hosts
 * that swan run --watch starts with, and says so if the library doesn't fit.
 * Another error goes into *log, as it is for swan doctor to explain. */
bool prepare(const char *lib, char **log) {
    *log = fmt("%s", "");
    project.lib = project.inc = fmt("%s", lib);
    project.archive = fmt("%s/lib/swan.o", lib);
    /* In curl ... | sh, stdin is the script. */
    dup2(open("/dev/null", O_RDONLY | O_CLOEXEC), STDIN_FILENO);
    if (explain_library()) {
        return false;
    }
    /* Root has no apps of its own, and with sudo this can be someone's home. */
    if (geteuid() == 0) {
        return true;
    }
    say_into(log);
    bool linked = watch_host(false, false) && watch_host(false, true);
    say_into(NULL);
    if (!linked && !**log) { /* not even a word from it */
        *log = fmt("%s didn't run\n", compiler());
    }
    return linked;
}
