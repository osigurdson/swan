/* swan run --watch: builds again when a file changes, and shows it.
 *
 * inotify says that something in the folders changed, and signalfd that a
 * signal came or the app ended. One io_uring waits for both, and for the time,
 * as src/core/io.c does in the apps. What changed is found by comparing the
 * names, sizes and times of the files that matter, so nothing depends on the
 * kind of event. */
#include "cli.h"
#include <dirent.h>
#include <errno.h>
#include <liburing.h>
#include <poll.h>
#include <regex.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/inotify.h>
#include <sys/stat.h>
#include <sys/vfs.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

enum { FILES = 1, SIGNALS = 2 }; /* what a completion is for */
enum { SETTLE_MS = 10, LOOK_MS = 250, STOP_MS = 2000 };

static struct {
    struct io_uring ring;
    bool files_armed, signals_armed;
    int inotify;
    bool look; /* a folder that can't be watched: look at the files now and then
                */
} loop;

static struct {
    pid_t pid;         /* the app, or 0 */
    char *folder;      /* of the hot modules */
    int module, shown; /* the numbers of the newest and the one in use */
    uint32_t host;     /* the checksum of what the host is made of */
    bool error_window;
    const char *main; /* the declaration of the app's main, for the host */
    bool takes_args;
} app;

/* What the watch compares. The checkout has its own, so that edits to the app
 * skip building the library. */
struct state {
    uint64_t checkout, project;
};

static int64_t now_ms(void) {
    struct timespec ts;

    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

/* Waiting. */

static void arm(int fd, uint64_t what) {
    struct io_uring_sqe *sqe = io_uring_get_sqe(&loop.ring);

    io_uring_prep_poll_add(sqe, fd, POLLIN);
    io_uring_sqe_set_data64(sqe, what);
}

/* Until something happens or the time is over; -1 is without end. Ends swan if
 * it was told to stop. */
static void wait_for(int64_t ms) {
    if (!loop.files_armed) {
        arm(loop.inotify, FILES);
        loop.files_armed = true;
    }
    if (!loop.signals_armed) {
        arm(signals_fd, SIGNALS);
        loop.signals_armed = true;
    }
    struct __kernel_timespec ts = {
        .tv_sec = ms / 1000,
        .tv_nsec = ms % 1000 * 1000000,
    };
    struct io_uring_cqe *cqe;
    int failed = io_uring_submit_and_wait_timeout(&loop.ring, &cqe, 1,
                                                  ms < 0 ? NULL : &ts, NULL);
    if (failed < 0 && failed != -ETIME && failed != -EINTR &&
        failed != -EAGAIN && failed != -EBUSY) {
        if (quitting) {
            poll(NULL, 0, 10);
            return;
        }
        die("can't wait for changes: %s", strerror(-failed));
    }
    bool signals = false;
    while (io_uring_peek_cqe(&loop.ring, &cqe) == 0) {
        if (io_uring_cqe_get_data64(cqe) == FILES) {
            _Alignas(struct inotify_event) char events[4096];
            loop.files_armed = false;
            while (read(loop.inotify, events, sizeof events) > 0) {
            }
        } else {
            loop.signals_armed = false;
            signals = true;
        }
        io_uring_cqe_seen(&loop.ring, cqe);
    }
    if (signals) {
        signals_take();
    }
}

/* The app. */

static void stop_app(void) {
    int64_t end = now_ms() + STOP_MS;

    if (!app.pid) {
        return;
    }
    kill(app.pid, SIGTERM);
    while (waitpid(app.pid, NULL, WNOHANG) == 0) {
        int64_t left = end - now_ms();
        if (left <= 0) {
            kill(app.pid, SIGKILL);
            waitpid(app.pid, NULL, 0);
            break;
        }
        wait_for(left);
    }
    app.pid = 0;
}

/* If the app has exited on its own, says so. It isn't restarted until the next
 * change, so an app that crashes at startup doesn't loop. */
static void check_app(void) {
    int status, signo;

    if (!app.pid || waitpid(app.pid, &status, WNOHANG) == 0) {
        return;
    }
    app.pid = 0;
    signo = WIFSIGNALED(status) ? WTERMSIG(status) : 0;
    if (signo == SIGSEGV || signo == SIGBUS || signo == SIGABRT ||
        signo == SIGFPE || signo == SIGILL || signo == SIGTRAP) {
        error("the app crashed: %s. To find the place, run it without --watch, "
              "or "
              "with --sanitize",
              strsignal(signo));
    }
    if (!status) {
        note("── the app exited; waiting for changes ──");
    } else {
        note("── the app exited with status %d; waiting for changes ──",
             signo ? 128 + signo : WEXITSTATUS(status));
    }
}

static void leave(void) {
    stop_app();
    if (app.folder) {
        remove_tree(app.folder);
    }
}

/* The files. */

/* File systems where another computer, or the one that this is a guest of, can
 * change a file without inotify hearing of it. */
static bool is_remote(const char *path) {
    static const uint32_t types[] = {
        0x6969,     /* NFS */
        0x517b,     /* SMB */
        0xff534d42, /* CIFS */
        0xfe534d42, /* SMB2 */
        0x01021997, /* 9P */
        0x65735546, /* FUSE */
        0x786f4256, /* VirtualBox */
        0x00c36400, /* Ceph */
    };
    struct statfs fs;

    if (statfs(path, &fs) == 0) {
        for (size_t i = 0; i < sizeof types / sizeof *types; i++) {
            if ((uint32_t)fs.f_type == types[i]) {
                return true;
            }
        }
    }
    return false;
}

/* Watching a folder again changes nothing, so this needs no list of them. */
static void watch_folder(const char *path) {
    if (inotify_add_watch(loop.inotify, path,
                          IN_CLOSE_WRITE | IN_ATTRIB | IN_CREATE | IN_DELETE |
                              IN_MOVED_FROM | IN_MOVED_TO | IN_ONLYDIR) < 0 &&
        errno != ENOENT && errno != ENOTDIR) {
        loop.look = true; /* there is a limit, and folders that can't be read */
    }
}

/* Added up, so the order of the files doesn't matter. */
static void add_file(uint64_t *sum, const char *path) {
    struct stat st;

    if (lstat(path, &st) < 0 || S_ISDIR(st.st_mode)) {
        return;
    }
    uint64_t parts[] = { (uint64_t)st.st_mtim.tv_sec,
                         (uint64_t)st.st_mtim.tv_nsec, (uint64_t)st.st_size,
                         (uint64_t)st.st_ino };
    uint64_t hash = 14695981039346656037u;
    for (size_t i = 0; i < sizeof parts; i++) {
        hash = (hash ^ ((unsigned char *)parts)[i]) * 1099511628211u;
    }
    for (; *path; path++) {
        hash = (hash ^ (unsigned char)*path) * 1099511628211u;
    }
    *sum += hash ^ hash >> 29;
}

static bool matters(const char *name) {
    return ends(name, ".h") || ends(name, ".slang") ||
           !strcmp(name, "swan.o") || !strcmp(name, "swan.c") ||
           !strcmp(name, ".swan-version") || !strcmp(name, ".swan-local");
}

/* The files in a folder and those below it that matter, or all of them. Each
 * folder is watched before it is read, so nothing falls in between. */
static void add_folder(uint64_t *sum, const char *path, bool all) {
    watch_folder(path);
    DIR *d = opendir(path);
    struct dirent *entry;

    while (d && (entry = readdir(d))) {
        const char *name = entry->d_name;
        if (!strcmp(name, ".") || !strcmp(name, "..") ||
            !strcmp(name, ".build") || !strcmp(name, ".git")) {
            continue;
        }
        bool folder = entry->d_type == DT_DIR;
        if (entry->d_type == DT_UNKNOWN) {
            struct stat st;
            folder = lstat(fmt("%s/%s", path, name), &st) == 0 &&
                     S_ISDIR(st.st_mode);
        }
        if (folder) {
            char *inner = fmt("%s/%s", path, name);
            add_folder(sum, inner, all || !strcmp(inner, in_root("fonts")));
        } else if (all || matters(name)) {
            add_file(sum, fmt("%s/%s", path, name));
        }
    }
    if (d) {
        closedir(d);
    }
}

/* This app's sources and pictures, the project's headers, and the linked
 * checkout. Saving another UI in the same folder doesn't restart this one. */
static struct state look(void) {
    static const char *const parts[] = { "src", "include", "fonts",
                                         "cli/templates" };
    struct state state = { 0 };
    void *mark = mem_mark();

    if (project.linked) {
        for (size_t i = 0; i < sizeof parts / sizeof *parts; i++) {
            add_folder(&state.checkout, fmt("%s/%s", project.linked, parts[i]),
                       true);
        }
        watch_folder(project.linked);
        add_file(&state.checkout, fmt("%s/Makefile", project.linked));
    }
    add_folder(&state.project, project.root, false);
    for (int i = 0; i < project.sources.count; i++) {
        watch_folder(dir_name(project.sources.at[i]));
        add_file(&state.project, project.sources.at[i]);
    }
    struct list pictures = image_files(&project.sources);
    for (int i = 0; i < pictures.count; i++) {
        const char *path = pictures.at[i];
        path = *path == '/' ? path : in_root(path);
        watch_folder(dir_name(path));
        add_file(&state.project, path);
    }
    mem_release(mark);
    return state;
}

static bool same(struct state a, struct state b) {
    return a.checkout == b.checkout && a.project == b.project;
}

/* Hot reload. */

/* Whether a line of the text matches. */
static bool line_like(const char *text, const char *pattern) {
    regex_t regex;
    bool found = false;
    char *line;

    if (regcomp(&regex, pattern, REG_EXTENDED | REG_NOSUB)) {
        return false;
    }
    while (!found && (line = next_line(&text))) {
        found = regexec(&regex, line, 0, NULL, 0) == 0;
    }
    regfree(&regex);
    return found;
}

#define MAIN "^[[:space:]]*int[[:space:]]+main[[:space:]]*\\([[:space:]]*"

/* Match the host call to the C entry point. The forced prototype checks the
 * signature at compile time, including on subsequent edits. */
bool hot_app(void) {
    const char *lib = project.lib ? project.lib : "";
    const char *header = fmt("%s/swan.h", project.inc);
    const char *source = read_file(project.sources.at[0], NULL);

    /* A project's own swan.c may be from before the host could block input. */
    bool old = project.own && !ends(project.archive, "/swan.o");
    if (!is_file(fmt("%s/templates/swan-host.h", lib)) || !source ||
        (old && !file_has(header, "sw_backdrop")) ||
        !line_like(source, "(sw|swan)_run[[:space:]]*\\(") ||
        strstr(source, "custom_theme")) {
        return false;
    }
    if (line_like(source, MAIN "void[[:space:]]*\\)")) {
        app.main = "int main(void);\n";
        app.takes_args = false;
    } else if (line_like(source, MAIN "int[[:space:]]")) {
        app.main = "int main(int, char **);\n";
        app.takes_args = true;
    } else {
        return false;
    }
    return true;
}

static char *no_colors(const char *s) {
    char *text = mem_new(strlen(s) + 1), *to = text;

    while (*s) {
        if (starts(s, "\033[")) {
            size_t len = 2 + strspn(s + 2, "0123456789;");
            if (s[len] == 'm' || s[len] == 'K') {
                s += len + 1;
                continue;
            }
        }
        *to++ = *s++;
    }
    return text;
}

/* The one line of the compiler's output that the window shows. slangc puts the
 * place and the detail on lines of their own. */
static const char *short_error(void) {
    const char *at = no_colors(compile_log ? compile_log : "");
    const char *message = NULL, *slang = NULL;
    char *line;

    while ((line = next_line(&at))) {
        message = message ? message : line;
        if (starts(line, "error[") && !slang) {
            const char *colon = strchr(line, ':');
            slang = colon && colon[1] == ' ' ? colon + 2 : line;
        }
        char *caret = strrchr(line, '^');
        struct list words = { 0 };
        add_words(&words, slang ? line : NULL);
        if (words.count > 0 && !strcmp(words.at[0], "-->")) {
            message =
                fmt("%s: error: %s", words.count > 1 ? words.at[1] : "", slang);
        }
        if (slang && caret) {
            caret += 1 + strspn(caret + 1, " ");
            return *caret ? fmt("%s: %s", message, caret) : message;
        }
        if (strstr(line, "error:") || strstr(line, "undefined reference") ||
            strstr(line, "multiple definition")) {
            return line;
        }
    }
    return message && *message ? message : "Build failed. See terminal.";
}

/* Tells the host what to show: the path of a module, or an error after a !. */
static void publish(const char *text) {
    write_file(fmt("%s/current", app.folder), fmt("%s\n", text));
}

static char *module_path(int number) {
    return fmt("%s/app-%d.so", app.folder, number);
}

/* Puts the host for this library in the folder, and stops the one from before.
 * A link of its own, as the cache can drop old ones and the host starts itself
 * again. */
static bool change_host(enum mode mode) {
    char *host = watch_host(mode == MODE_DEBUG, app.takes_args);
    char *own = fmt("%s/host", app.folder);

    if (!host) {
        return false;
    }
    if (same_files(host, own)) {
        return true;
    }
    stop_app();
    unlink(own);
    if (link(host, own) < 0) {
        copy_file(host, own);
    }
    return true;
}

/* What the host is made of, by names, sizes and times. */
static uint64_t host_parts(void) {
    uint64_t sum = 0;

    add_file(&sum, project.archive);
    add_file(&sum, fmt("%s/swan.h", project.inc));
    add_file(&sum, fmt("%s/templates/hot-host.c", project.lib));
    add_file(&sum, fmt("%s/templates/swan-host.h", project.lib));
    return sum;
}

static void start_host(const char *out, const struct list *app_args) {
    struct list args = { 0 };

    add_each(&args, fmt("%s/host", app.folder), fmt("%s/current", app.folder),
             out, NULL);
    if (app_args) {
        add_list(&args, app_args);
    }
    app.pid = start_beside(&args);
}

static bool hot_build(enum mode mode, const char *out,
                      const struct list *app_args) {
    char *module = module_path(++app.module);
    bool built = compile(mode, module, app.folder);

    if (!built) {
        publish(fmt("!%s", short_error()));
        if (app.pid) {
            return false;
        }
    }
    uint64_t made_of = host_parts();
    if (made_of != app.host) {
        if (!change_host(mode)) {
            return false;
        }
        app.host = made_of;
    }
    if (!built) {
        /* The first successful build must measure the actual app window. */
        char *size = fmt("%s", getenv("SWAN_SIZE_FILE"));
        unsetenv("SWAN_SIZE_FILE");
        start_host(out, NULL);
        setenv("SWAN_SIZE_FILE", size, 1);
        app.error_window = true;
        return false;
    }
    if (app.error_window) {
        stop_app();
        app.error_window = false;
    }
    publish(module);
    /* Keep the current and previous file so a reader of the old manifest can
     * still finish opening it. Mapped modules survive unlink on Linux. */
    struct list modules = names_in(app.folder, ".so");
    for (int i = 0; i < modules.count; i++) {
        const char *path = fmt("%s/%s", app.folder, modules.at[i]);
        if (strcmp(path, module) && strcmp(path, module_path(app.shown))) {
            unlink(path);
        }
    }
    app.shown = app.module;
    if (!app.pid) {
        start_host(out, app_args);
    }
    return true;
}

/* The loop. */

static struct state seen;

/* Starts watching, before the first build. */
void watch_open(void) {
    int failed = io_uring_queue_init(8, &loop.ring, 0);

    /* The app needs the same, so there is no other way to go on. */
    if (failed == -EPERM || failed == -EACCES) {
        die("io_uring is blocked on this system, and swan needs it; check the "
            "kernel.io_uring_disabled sysctl, or the container's seccomp "
            "profile");
    }
    /* Linux 5.11: waiting with a timeout, without a timeout request. */
    if (failed == -ENOSYS ||
        (!failed && !(loop.ring.features & IORING_FEAT_EXT_ARG))) {
        die("swan needs io_uring from Linux 5.11 or later");
    }
    if (failed < 0) {
        die("can't set up io_uring: %s", strerror(-failed));
    }
    loop.inotify = inotify_init1(IN_CLOEXEC | IN_NONBLOCK);
    if (loop.inotify < 0) {
        die("can't watch files: %s", strerror(errno));
    }
    loop.look = is_remote(project.root) ||
                (project.linked && is_remote(project.linked));
    /* A message to a terminal that has gone must not leave the app running. */
    signal(SIGPIPE, SIG_IGN);
    on_quit = leave;
    seen = look();
}

static bool sources_exist(void) {
    for (int i = 0; i < project.sources.count; i++) {
        if (!is_file(project.sources.at[i])) {
            error("%s doesn't exist", project.sources.at[i]);
            return false;
        }
    }
    return true;
}

/* Waits until something changed, and a burst of saves is over. */
static void wait_for_change(void) {
    struct state now = look(), next;

    while (same(now, seen)) {
        check_app();
        wait_for(loop.look ? LOOK_MS : -1);
        now = look();
    }
    for (;;) {
        int64_t end = now_ms() + SETTLE_MS, left;
        while ((left = end - now_ms()) > 0) {
            wait_for(left);
        }
        next = look();
        if (same(now, next)) {
            break;
        }
        now = next;
    }
    check_app();
    seen = now;
}

/* Normal executables are already built. */
noreturn void watch(enum mode mode, bool hot, const struct list *app_args) {
    const char *out = in_root(fmt(".build/%s", app_name()));
    struct list command = { 0 };

    add(&command, out);
    add_list(&command, app_args);
    /* The app keeps its window size here, so a restart opens at the size it was
     * resized to. A new watch starts from the app's own size. */
    char *size = in_root(fmt(".build/%s.size", app_name()));
    setenv("SWAN_SIZE_FILE", size, 1);
    unlink(size);
    /* The host has another name and place than the app, so say where the app
     * keeps its settings. Without --watch it finds the same file by itself. */
    setenv("SWAN_PREFS_FILE", in_root(fmt(".build/%s.prefs.toml", app_name())),
           0);

    uint64_t built_checkout = seen.checkout;
    if (hot) {
        char *folder = in_root(".build/hot.XXXXXX");
        if (!mkdtemp(folder)) {
            die("can't make a folder in %s: %s", pretty(in_root(".build")),
                strerror(errno));
        }
        app.folder = folder;
        write_file(fmt("%s/main.h", folder), app.main);
        void *mark = mem_mark();
        if (!hot_build(mode, out, app_args)) {
            note("hot build failed; waiting for changes");
        }
        mem_release(mark);
    } else {
        app.pid = start_beside(&command);
    }
    note("watching %s%s%s (Ctrl-C to stop)", pretty(project.root),
         project.linked ? " and " : "",
         project.linked ? pretty(project.linked) : "");
    for (void *mark = mem_mark();; mem_release(mark)) {
        wait_for_change();
        const char *kept = app.pid ? "still running the previous version"
                                   : "waiting for changes";
        int64_t started = now_ms();
        if (!build_project_swan()) {
            note("── swan didn't build; %s ──", kept);
            continue;
        }
        if (project.linked && seen.checkout != built_checkout) {
            if (!build_dist(project.linked, "dist")) {
                note("── swan didn't build; %s ──", kept);
                continue;
            }
            built_checkout = seen.checkout;
        }
        if (!sources_exist()) {
            note("── build failed; %s ──", kept);
            continue;
        }
        write_compile_db();
        if (hot) {
            if (hot_build(mode, out, app_args)) {
                note("── hot rebuilt in %lldms ──",
                     (long long)(now_ms() - started));
            } else {
                note("── hot build failed; %s ──", kept);
            }
        } else if (compile(mode, out, NULL)) {
            stop_app();
            note("── rebuilt in %lldms ──", (long long)(now_ms() - started));
            app.pid = start_beside(&command);
        } else {
            note("── build failed; %s ──", kept);
        }
    }
}
