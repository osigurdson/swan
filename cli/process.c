/* Running other programs, stopping, and locks.
 *
 * Signals are blocked, and read where swan waits. So Ctrl+C can't come at a bad
 * moment, and whatever swan started is stopped before it ends. */
#include "cli.h"
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/prctl.h>
#include <sys/signalfd.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

int signals_fd = -1;
bool quitting;
void (*on_quit)(void);
static sigset_t mask_before;
static pid_t running;      /* by run */
static bool running_group; /* it has a process group of its own */
static pid_t helpers[8];
static const char *temps[8];

void signals_open(void) {
    static const int stops[] = { SIGINT, SIGTERM, SIGHUP, SIGQUIT };
    sigset_t set;

    /* Whoever started swan may ignore this one, and then we would never hear.
     */
    signal(SIGCHLD, SIG_DFL);
    sigemptyset(&set);
    sigaddset(&set, SIGCHLD);
    for (size_t i = 0; i < sizeof stops / sizeof *stops; i++) {
        struct sigaction before;
        sigaction(stops[i], NULL, &before);
        if (before.sa_handler != SIG_IGN) { /* as nohup asks */
            sigaddset(&set, stops[i]);
        }
    }
    sigprocmask(SIG_BLOCK, &set, &mask_before);
    signals_fd = signalfd(-1, &set, SFD_CLOEXEC | SFD_NONBLOCK);
    if (signals_fd < 0) {
        die("can't wait for signals: %s", strerror(errno));
    }
}

static void clean_up(void) {
    quitting = true;
    if (running > 0) {
        /* All of the group, as cc doesn't stop the compiler that it runs. */
        kill(running_group ? -running : running, SIGTERM);
        waitpid(running, NULL, 0);
        running = 0;
    }
    for (size_t i = 0; i < sizeof helpers / sizeof *helpers; i++) {
        if (helpers[i] > 0) {
            kill(helpers[i], SIGTERM);
        }
    }
    for (size_t i = 0; i < sizeof helpers / sizeof *helpers; i++) {
        if (helpers[i] > 0) {
            waitpid(helpers[i], NULL, 0);
        }
    }
    if (on_quit) {
        on_quit();
    }
    for (size_t i = 0; i < sizeof temps / sizeof *temps; i++) {
        if (temps[i]) {
            unlink(temps[i]);
        }
    }
    fflush(stdout);
}

noreturn void quit(int status) {
    if (!quitting) {
        clean_up();
    }
    exit(status);
}

void signals_take(void) {
    struct signalfd_siginfo info;

    while (read(signals_fd, &info, sizeof info) == sizeof info) {
        int signo = (int)info.ssi_signo;
        if (signo == SIGCHLD || quitting) {
            continue;
        }
        clean_up();
        if (on_quit) {
            exit(signo == SIGHUP ? 128 + SIGTERM : 128 + signo);
        }
        /* As the signal would have, so that a shell script stops too. */
        signal(signo, SIG_DFL);
        sigprocmask(SIG_SETMASK, &mask_before, NULL);
        raise(signo);
        exit(128 + signo); /* it was blocked or ignored when swan started */
    }
}

void temp_add(const char *path) {
    for (size_t i = 0; i < sizeof temps / sizeof *temps; i++) {
        if (!temps[i]) {
            temps[i] = path;
            return;
        }
    }
}

void temp_done(const char *path) {
    for (size_t i = 0; i < sizeof temps / sizeof *temps; i++) {
        if (temps[i] == path) {
            temps[i] = NULL;
        }
    }
}

bool have(const char *tool) {
    const char *path = getenv("PATH");

    if (strchr(tool, '/')) {
        return is_file(tool) && access(tool, X_OK) == 0;
    }
    for (const char *at = path; at; at = strchr(at, ':')) {
        at += *at == ':';
        int len = (int)strcspn(at, ":");
        const char *file = fmt("%.*s/%s", len ? len : 1, len ? at : ".", tool);
        if (is_file(file) && access(file, X_OK) == 0) {
            return true;
        }
    }
    return false;
}

/* In the child, or instead of swan. Says what a shell would. */
static noreturn void execute(const struct list *args) {
    if (signals_fd >= 0) {
        sigprocmask(SIG_SETMASK, &mask_before, NULL);
    }
    if (on_quit) {
        signal(SIGPIPE, SIG_DFL); /* swan run --watch ignores it */
    }
    if (!args->count) {
        _exit(127);
    }
    execvp(args->at[0], args->at);
    int error = errno;
    const char *why = error == ENOENT && !strchr(args->at[0], '/')
                          ? "command not found"
                          : strerror(error);
    show(fmt("%s: %s\n", args->at[0], why));
    _exit(error == ENOENT ? 127 : 126);
}

noreturn void become(const struct list *args) {
    fflush(stdout);
    execute(args);
}

static int status_of(int status) {
    return WIFSIGNALED(status) ? 128 + WTERMSIG(status) : WEXITSTATUS(status);
}

struct text {
    char *at;
    size_t len, room;
};

/* Whether there may be more later. */
static bool read_some(int fd, struct text *text) {
    char part[16384];
    ssize_t n;

    while ((n = read(fd, part, sizeof part)) > 0) {
        if (text->len + (size_t)n + 1 > text->room) {
            size_t room = 2 * (text->len + (size_t)n + 1);
            char *at = mem_new(room);
            if (text->len) {
                memcpy(at, text->at, text->len);
            }
            text->at = at;
            text->room = room;
        }
        memcpy(text->at + text->len, part, (size_t)n);
        text->len += (size_t)n;
        text->at[text->len] = 0;
    }
    return n < 0 && (errno == EAGAIN || errno == EINTR);
}

int run_with(const struct list *args, const char *input, enum run how,
             char **output) {
    int out[2] = { -1, -1 }, in[2] = { -1, -1 };
    struct text text = { 0 };
    bool kept = how == RUN_BOTH || how == RUN_OUTPUT;

    if ((kept && pipe2(out, O_CLOEXEC) < 0) ||
        (input && pipe2(in, O_CLOEXEC) < 0)) {
        die("can't make a pipe: %s", strerror(errno));
    }
    if (input) {
        /* Only ever a few lines, which fit in the pipe. */
        ssize_t n = write(in[1], input, strlen(input));
        (void)n;
        close(in[1]);
    }
    fflush(stdout);
    pid_t child = fork();
    if (child < 0) {
        die("can't start %s: %s", args->at[0], strerror(errno));
    }
    /* One that is shown may read from the terminal, which only the group in
     * front can. Set on both sides, as either can be first. */
    if (kept) {
        setpgid(child, 0);
    }
    if (!child) {
        if (input) {
            dup2(in[0], STDIN_FILENO);
        }
        if (kept) {
            dup2(out[1], STDOUT_FILENO);
            int null = open("/dev/null", O_WRONLY | O_CLOEXEC);
            dup2(how == RUN_BOTH ? out[1] : null, STDERR_FILENO);
        } else if (how == RUN_ASIDE) {
            dup2(STDERR_FILENO, STDOUT_FILENO);
        }
        execute(args);
    }
    running_group = kept;
    running = child;
    if (input) {
        close(in[0]);
    }
    if (kept) {
        close(out[1]);
        fcntl(out[0], F_SETFL, O_NONBLOCK);
    }

    /* Until it ends, and not until its output does: it may leave something
     * behind that has the pipe too. */
    struct pollfd fds[2] = {
        { .fd = signals_fd, .events = POLLIN },
        { .fd = out[0], .events = POLLIN },
    };
    int status = 0;
    while (waitpid(running, &status, WNOHANG) == 0) {
        poll(fds, 2, -1);
        if (fds[1].revents && !read_some(out[0], &text)) {
            fds[1].fd = -1;
        }
        signals_take();
    }
    running = 0;
    if (fds[1].fd >= 0) {
        read_some(out[0], &text);
    }
    if (out[0] >= 0) {
        close(out[0]);
    }
    if (output) {
        *output = text.at ? text.at : fmt("%s", "");
    }
    return status_of(status);
}

int run(const struct list *args, enum run how, char **output) {
    return run_with(args, NULL, how, output);
}

pid_t start_helper(void) {
    pid_t self = getpid();

    fflush(stdout);
    pid_t child = fork();
    if (!child) {
        memset(helpers, 0, sizeof helpers); /* they are not its own */
        prctl(PR_SET_PDEATHSIG, SIGTERM);
        if (getppid() != self) {
            _exit(1);
        }
    }
    for (size_t i = 0; child > 0 && i < sizeof helpers / sizeof *helpers; i++) {
        if (!helpers[i]) {
            helpers[i] = child;
            break;
        }
    }
    return child;
}

bool helper_ended(pid_t helper, int *status) {
    if (waitpid(helper, status, WNOHANG) == 0) {
        return false;
    }
    for (size_t i = 0; i < sizeof helpers / sizeof *helpers; i++) {
        if (helpers[i] == helper) {
            helpers[i] = 0;
        }
    }
    return true;
}

pid_t start_beside(const struct list *args) {
    pid_t self = getpid();

    fflush(stdout);
    pid_t child = fork();
    if (child < 0) {
        die("can't start %s: %s", args->at[0], strerror(errno));
    }
    if (!child) {
        /* As sh starts something with &: Ctrl+C reaches it through swan, which
         * then stops it. If swan is killed, it goes too. */
        signal(SIGINT, SIG_IGN);
        signal(SIGQUIT, SIG_IGN);
        prctl(PR_SET_PDEATHSIG, SIGTERM);
        if (getppid() != self) {
            _exit(1);
        }
        int null = open("/dev/null", O_RDONLY | O_CLOEXEC);
        dup2(null, STDIN_FILENO);
        execute(args);
    }
    return child;
}

/* Locks. */

int lock_take(const char *path) {
    int fd = open(path, O_RDWR | O_CREAT | O_CLOEXEC, 0666);

    if (fd < 0) {
        return -1;
    }
    while (flock(fd, LOCK_EX | LOCK_NB) < 0) {
        if (errno != EWOULDBLOCK && errno != EINTR) {
            break; /* a file system without locks */
        }
        struct pollfd signals = { .fd = signals_fd, .events = POLLIN };
        poll(&signals, 1, 20);
        signals_take();
    }
    return fd;
}

void lock_drop(int lock) {
    if (lock >= 0) {
        close(lock);
    }
}
