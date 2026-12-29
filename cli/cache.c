/* The parts of swan that every project shares, compiled once per user: the
 * library that apps link, and for swan run --watch a library of its own and the
 * host that holds the window. The installers compile them all, so that nobody
 * waits at a first build. */
#include "cli.h"
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

/* Old ones go when there are more of a kind: a linked checkout makes one for
 * each change to the library. */
enum { KEPT = 8 };

/* What the parts for --watch depend on is in their names. */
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

static char *library_path(void) {
    char *key = fmt("%s\n", compiler_version());
    static const char *const files[] = { "swan.c", "swan.h", "swan-system.h" };

    for (int i = 0; i < 3; i++) {
        key = fmt("%s%s", key, file_key(fmt("%s/%s", project.inc, files[i])));
    }
    return fmt("%s/swan-%016llx.o", watch_folder_path(),
               (unsigned long long)hash_text(key));
}

static const char *or_empty(const char *s) {
    return s ? s : "";
}

static char *host_source(void) {
    return fmt("%s/templates/hot-host.c", project.lib);
}

static char *host_path(bool sanitize, bool args, const char *library) {
    char *key =
        fmt("%s\n%s%d %d\n%s\n%s\n", library, file_key(host_source()), sanitize,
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

/* The library with what only the host needs, from swan.c for linked, installed
 * and vendored libraries alike. NULL if it doesn't compile. */
char *watch_library(void) {
    char *path = library_path();

    if (cached(path)) {
        return path;
    }
    note("setting up swan's --watch (takes a few seconds, once) ...");
    make_dirs(watch_folder_path());
    int lock = lock_take(fmt("%s/.library.lock", watch_folder_path()));
    bool built = cached(path); /* by another swan, while this one waited */
    if (!built) {
        char *temp = fmt("%s/.%d.o", watch_folder_path(), getpid());
        temp_add(temp);
        built = compile_swan_c(fmt("%s/swan.c", project.inc), temp,
                               "-DSWAN_BACKDROP");
        if (built) {
            move_file(temp, path);
            drop_old("swan-");
        }
        temp_done(temp);
    }
    lock_drop(lock);
    return built ? path : NULL;
}

static bool compile_host(bool sanitize, bool takes_args, const char *library,
                         const char *out) {
    struct list args = { 0 }, wayland = { 0 };
    char *libs, *log;

    add_each(&wayland, "wayland-client", "xkbcommon", NULL);
    if (!package_flags("--libs", &wayland, &libs)) {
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
             host_source(), library, NULL);
    add_words(&args, libs);
    add_each(&args, "-lm", "-ldl", "-pthread", NULL);
    add_words(&args, getenv("LDFLAGS"));
    int status = run(&args, RUN_BOTH, &log);
    show(log);
    return !status;
}

/* The program that holds the window while modules come and go, for apps whose
 * main takes arguments or doesn't. NULL if it doesn't compile. */
char *watch_host(bool sanitize, bool args) {
    const char *library = watch_library();

    if (!library) {
        return NULL;
    }
    char *path = host_path(sanitize, args, library);
    if (cached(path)) {
        return path;
    }
    int lock = lock_take(fmt("%s/.host.lock", watch_folder_path()));
    bool built = cached(path);
    if (!built) {
        char *temp = fmt("%s/.%d.host", watch_folder_path(), getpid());
        temp_add(temp);
        built = compile_host(sanitize, args, library, temp);
        if (built) {
            move_file(temp, path);
            drop_old("host-");
        }
        temp_done(temp);
    }
    lock_drop(lock);
    return built ? path : NULL;
}

/* Preparing. */

enum part { APPS, WATCH, HOST, HOST_ARGS, PARTS };
static const char *const part_names[] = {
    "the library",
    "the library for --watch",
    "the window for --watch",
    "the window for --watch, with arguments",
};

static bool is_ready(enum part part) {
    char *version = lib_info(project.lib, "version");

    if (part == APPS) {
        return library_built(project.lib, fmt("%s/%s", places.cache, version));
    }
    char *library = library_path();
    return is_file(
        part == WATCH ? library : host_path(false, part == HOST_ARGS, library));
}

/* On its own, as it can end with an error, which is for swan doctor to explain.
 */
static pid_t start_part(enum part part) {
    pid_t child = start_helper();

    if (child == 0) {
        dup2(open("/dev/null", O_WRONLY | O_CLOEXEC), STDERR_FILENO);
        quit(!(part == APPS    ? build_library(project.lib)
               : part == WATCH ? watch_library() != NULL
                               : watch_host(false, part == HOST_ARGS) != NULL));
    }
    return child;
}

static void show_progress(const char *version, int done, int all, long seconds,
                          const char *busy) {
    enum { WIDTH = 20 };
    char *bar = fmt("%s", "");

    for (int i = 0; i < WIDTH; i++) {
        bar = fmt("%s%s", bar, i < done * WIDTH / all ? "█" : "░");
    }
    show(fmt("\r\033[Kcompiling swan %s %s%s%s %d of %d, %ld s  %s%s%s",
             version, colors.green, bar, colors.reset, done, all, seconds,
             colors.dim, busy, colors.reset));
}

static long seconds_since(const struct timespec *start) {
    struct timespec now;

    clock_gettime(CLOCK_MONOTONIC, &now);
    return now.tv_sec - start->tv_sec - (now.tv_nsec < start->tv_nsec);
}

/* Compiles what isn't there yet of a version, side by side. A compiler doesn't
 * say how far it is, so what counts is the finished parts, and the time. False
 * if something didn't compile. */
bool prepare(const char *lib) {
    pid_t pids[PARTS] = { 0 };
    bool ready[PARTS], failed = false, terminal = isatty(STDERR_FILENO);
    struct timespec start;
    int all = 0, done = 0;

    project.lib = project.inc = fmt("%s", lib);
    if (!is_file(host_source())) {
        return build_library(lib); /* a version from before the host */
    }
    for (int i = 0; i < PARTS; i++) {
        ready[i] = is_ready(i);
        all += !ready[i];
    }
    if (!all) {
        return true;
    }
    char *version = lib_info(lib, "version");
    if (!terminal) {
        say("compiling swan %s (takes a few seconds) ...", version);
    }
    clock_gettime(CLOCK_MONOTONIC, &start);
    /* In curl ... | sh, stdin is the script. */
    dup2(open("/dev/null", O_RDONLY | O_CLOEXEC), STDIN_FILENO);
    for (void *mark = mem_mark();; mem_release(mark)) {
        const char *busy = NULL;
        bool running = false;
        for (int i = 0; i < PARTS; i++) {
            int status;
            /* The hosts link the library for --watch. */
            if (!ready[i] && !pids[i] && !failed &&
                (i < HOST || ready[WATCH])) {
                pids[i] = start_part(i);
                failed = failed || pids[i] < 0;
            }
            if (pids[i] > 0 && helper_ended(pids[i], &status)) {
                pids[i] = -1;
                ready[i] = !status;
                failed = failed || status;
                done += !status;
                if (!status && !terminal) {
                    say("compiled %s (%d of %d)", part_names[i], done, all);
                }
            }
            running = running || pids[i] > 0 || (!pids[i] && !ready[i]);
            busy = !busy && pids[i] > 0 ? part_names[i] : busy;
        }
        if (failed ? !busy : !running) {
            break;
        }
        if (terminal) {
            show_progress(version, done, all, seconds_since(&start),
                          or_empty(busy));
        }
        struct pollfd signals = { .fd = signals_fd, .events = POLLIN };
        poll(&signals, 1, 200);
        signals_take();
    }
    if (terminal) {
        show("\r\033[K");
        if (!failed) {
            say("compiled swan %s in %ld s", version, seconds_since(&start));
        }
    }
    return !failed;
}
