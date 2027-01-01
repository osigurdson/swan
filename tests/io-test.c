/* Event sources on a real ring: timers, reads, watches, cancelling and the
 * scopes swan run --watch uses. Without io_uring only the timers are tested. */
#define _GNU_SOURCE
#include "io.h"
#include "swan-host.h"
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/netlink.h>
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

struct state {
    int ticks, reads, changes, id;
    int fd;
    ptrdiff_t n;
    char buf[64];
    pthread_t thread;
};

static struct io_loop loop;
static int display[2];

/* Run the loop until *count reaches want, or for limit ms. */
static bool run(const int *count, int want, int limit) {
    int64_t end = io_now() + limit;
    bool ready;

    while (*count < want && io_now() < end) {
        assert(io_wait(&loop, display[0], end - io_now(), &ready) == 0);
        assert(!ready);
        io_dispatch(&loop);
    }
    return *count >= want;
}

static bool tick(sw_io *io, void *data) {
    struct state *s = data;

    s->ticks++;
    s->thread = pthread_self();
    if (s->id && s->ticks == 3) {
        sw_io_cancel(io, s->id);
    }
    return s->ticks == 1;
}

static bool got(sw_io *io, void *data, ptrdiff_t n) {
    struct state *s = data;

    s->reads++;
    s->n = n;
    if (n > 0) {
        sw_io_read(io, s->fd, s->buf, sizeof s->buf, got);
    }
    return n > 0;
}

static bool changed(sw_io *io, void *data) {
    (void)io;
    ((struct state *)data)->changes++;
    return true;
}

static void put(const char *path, const char *text) {
    FILE *f = fopen(path, "w");

    assert(f && fputs(text, f) >= 0 && fclose(f) == 0);
}

static void test_ticks(void) {
    struct io_loop headless = { 0 };
    struct state s = { 0 };
    sw_io io = { .loop = &headless, .state = &s };

    assert(sw_io_every(&io, 60000, tick));
    assert(sw_io_read(&io, 0, s.buf, sizeof s.buf, got));
    assert(io_tick(&headless) && s.ticks == 1);
    assert(!io_tick(&headless) && s.ticks == 2);
    assert(!s.reads);
    io_loop_close(&headless);
}

static void test_timers(void) {
    struct state s = { 0 };
    sw_io io = { .loop = &loop, .state = &s };

    /* The first call is due at once, the others on schedule. */
    int64_t start = io_now();
    s.id = sw_io_every(&io, 20, tick);
    assert(s.id && io_dispatch(&loop) && s.ticks == 1);
    assert(run(&s.ticks, 3, 5000));
    assert(io_now() - start >= 40);
    /* It cancelled itself on the third. */
    assert(!run(&s.ticks, 4, 60) && !loop.ops);
}

static void test_reads(int flags) {
    struct state s = { 0 };
    sw_io io = { .loop = &loop, .state = &s };
    int fds[2];

    assert(pipe2(fds, O_CLOEXEC | flags) == 0);
    s.fd = fds[0];
    assert(sw_io_read(&io, s.fd, s.buf, sizeof s.buf, got));
    assert(!run(&s.reads, 1, 30));
    assert(write(fds[1], "hello", 5) == 5);
    assert(run(&s.reads, 1, 5000) && s.n == 5);
    assert(!memcmp(s.buf, "hello", 5));
    close(fds[1]);
    assert(run(&s.reads, 2, 5000) && s.n == 0 && !loop.ops);
    close(fds[0]);

    /* Once cancelled, data goes to the next reader and buf is ours. */
    assert(pipe2(fds, O_CLOEXEC | flags) == 0);
    s = (struct state){ .fd = fds[0] };
    int id = sw_io_read(&io, s.fd, s.buf, sizeof s.buf, got);
    assert(!run(&s.reads, 1, 30));
    sw_io_cancel(&io, id);
    assert(!loop.ops && write(fds[1], "x", 1) == 1);
    assert(!run(&s.reads, 1, 30) && !s.buf[0]);
    close(fds[0]);
    close(fds[1]);

    /* Files continue from their position, and errors arrive as -errno. */
    put("file", "abc");
    s = (struct state){ .fd = open("file", O_RDONLY | O_CLOEXEC) };
    assert(sw_io_read(&io, s.fd, s.buf, sizeof s.buf, got));
    assert(run(&s.reads, 2, 5000) && s.n == 0);
    assert(!memcmp(s.buf, "abc", 3));
    close(s.fd);
    s = (struct state){ .fd = -1 };
    assert(sw_io_read(&io, s.fd, s.buf, sizeof s.buf, got));
    assert(run(&s.reads, 1, 5000) && s.n == -EBADF);
}

static bool wrote(sw_io *io, void *data, ptrdiff_t n) {
    struct state *s = data;

    (void)io;
    s->reads++;
    s->n = n;
    return true;
}

/* A write of far more than a pipe holds, to a slow reader. */
static void test_writes(int flags) {
    enum { BIG = 1000003 };
    static char big[BIG], back[BIG];
    struct state s = { 0 };
    sw_io io = { .loop = &loop, .state = &s };
    int fds[2];
    size_t total = 0;

    for (int i = 0; i < BIG; i++)
        big[i] = (char)(i * 7 + i / 251);
    assert(pipe2(fds, O_CLOEXEC | flags) == 0);
    assert(sw_io_write(&io, fds[1], big, BIG, wrote));
    assert(!run(&s.reads, 1, 30)); /* full, and nobody reads */
    fcntl(fds[0], F_SETFL, O_NONBLOCK);
    for (int64_t end = io_now() + 5000; total < BIG && io_now() < end;) {
        size_t room = BIG - total;
        ssize_t n = read(fds[0], back + total, room < 30011 ? room : 30011);
        if (n > 0)
            total += (size_t)n;
        assert(total == BIG || !s.reads || total + 65536 >= BIG);
        run(&s.reads, 1, 1);
    }
    assert(run(&s.reads, 1, 5000) && s.reads == 1 && s.n == BIG);
    assert(total == BIG && !memcmp(big, back, BIG) && !loop.ops);

    /* Cancelled halfway: the buffer is ours again, and no more arrives. */
    int id = sw_io_write(&io, fds[1], big, BIG, wrote);
    assert(!run(&s.reads, 2, 30));
    sw_io_cancel(&io, id);
    assert(!loop.ops);
    while (read(fds[0], back, BIG) > 0) {
    }
    assert(!run(&s.reads, 2, 30) && read(fds[0], back, 1) < 0);

    /* The reader goes away while it waits, and then was gone from the start.
     * SIGPIPE would end this test. */
    assert(sw_io_write(&io, fds[1], big, BIG, wrote));
    assert(!run(&s.reads, 2, 30));
    close(fds[0]);
    assert(run(&s.reads, 2, 5000) && s.n == -EPIPE && !loop.ops);
    assert(sw_io_write(&io, fds[1], "x", 1, wrote));
    assert(run(&s.reads, 3, 5000) && s.n == -EPIPE && !loop.ops);
    close(fds[1]);

    /* A socket whose other end has gone, too. */
    assert(socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, fds) == 0);
    close(fds[0]);
    assert(sw_io_write(&io, fds[1], "x", 1, wrote));
    assert(run(&s.reads, 4, 5000) && s.n == -EPIPE);
    close(fds[1]);

    /* Files go on from their position. Nothing at all is fine. */
    int fd = open("file", O_RDWR | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    assert(sw_io_write(&io, fd, "abc", 3, wrote));
    assert(run(&s.reads, 5, 5000) && s.n == 3);
    assert(sw_io_write(&io, fd, "", 0, wrote));
    assert(run(&s.reads, 6, 5000) && s.n == 0);
    assert(sw_io_write(&io, fd, "de", 2, wrote));
    assert(run(&s.reads, 7, 5000) && s.n == 2);
    assert(pread(fd, back, 9, 0) == 5 && !memcmp(back, "abcde", 5));
    close(fd);
    assert(sw_io_write(&io, -1, "x", 1, wrote));
    assert(run(&s.reads, 8, 5000) && s.n == -EBADF && !loop.ops);
    fd = open("/dev/full", O_WRONLY | O_CLOEXEC);
    assert(sw_io_write(&io, fd, "x", 1, wrote));
    assert(run(&s.reads, 9, 5000) && s.n == -ENOSPC && !loop.ops);
    close(fd);
}

/* Only the default for SIGPIPE is replaced. */
static void test_broken_pipe_choice(void) {
    struct state s = { 0 };
    sw_io io = { .loop = &loop, .state = &s };
    struct sigaction now;

    assert(sigaction(SIGPIPE, NULL, &now) == 0);
    assert(now.sa_handler != SIG_DFL && now.sa_handler != SIG_IGN);
    signal(SIGPIPE, SIG_IGN);
    sw_io_cancel(&io, sw_io_write(&io, display[1], "x", 1, wrote));
    assert(sigaction(SIGPIPE, NULL, &now) == 0 && now.sa_handler == SIG_IGN);
    signal(SIGPIPE, SIG_DFL);
}

/* More reads than the ring has room for. */
static void test_many(void) {
    enum { MANY = 100 };
    static struct state all[MANY];
    sw_io io[MANY];
    int fds[MANY][2];
    int64_t end = io_now() + 5000;
    int done = 0;
    bool ready;

    for (int i = 0; i < MANY; i++) {
        assert(pipe2(fds[i], O_CLOEXEC) == 0);
        all[i].fd = fds[i][0];
        io[i] = (sw_io){ .loop = &loop, .state = &all[i] };
        assert(sw_io_read(&io[i], all[i].fd, all[i].buf, 1, got));
        assert(write(fds[i][1], "y", 1) == 1);
        close(fds[i][1]);
    }
    while (done < MANY && io_now() < end) {
        assert(io_wait(&loop, display[0], 1000, &ready) == 0);
        io_dispatch(&loop);
        done = 0;
        for (int i = 0; i < MANY; i++) {
            done += all[i].reads == 2;
        }
    }
    assert(done == MANY && !loop.ops);
    for (int i = 0; i < MANY; i++) {
        close(fds[i][0]);
    }
}

static void test_watch(void) {
    struct state s = { 0 };
    sw_io io = { .loop = &loop, .state = &s };

    assert(!sw_io_watch(&io, "missing/file", changed));
    assert(!sw_io_watch(&io, "", changed));
    int id = sw_io_watch(&io, "watched", changed);
    assert(id && !run(&s.changes, 1, 30));
    put("other", "1");
    assert(!run(&s.changes, 1, 60));
    put("watched", "1"); /* created */
    assert(run(&s.changes, 1, 5000));
    run(&s.changes, 1000, 30); /* let the burst finish */
    int before = s.changes;
    put("new", "2");
    assert(rename("new", "watched") == 0); /* replaced */
    assert(run(&s.changes, before + 1, 5000));
    run(&s.changes, 1000, 30);
    sw_io_cancel(&io, id);
    before = s.changes;
    put("watched", "3");
    assert(!run(&s.changes, before + 1, 60) && !loop.ops);

    /* A folder reports any entry. */
    assert(mkdir("folder", 0700) == 0);
    assert(sw_io_watch(&io, "folder", changed));
    put("folder/entry", "1");
    assert(run(&s.changes, before + 1, 5000));
    io_loop_close(&loop);
    assert(io_loop_open(&loop) == 0);
}

/* Send a device event as the kernel would. Allowed in our own namespace, unless
 * the system gives us no capabilities there. */
static bool try_event(int fd, const char *subsystem) {
    struct sockaddr_nl to = { .nl_family = AF_NETLINK, .nl_groups = 1 };
    struct {
        struct nlmsghdr header;
        char text[256];
    } message = { 0 };
    int len = snprintf(message.text, sizeof message.text,
                       "change@/devices/x%cACTION=change%cSUBSYSTEM=%s%c"
                       "SEQNUM=1",
                       0, 0, subsystem, 0);

    message.header.nlmsg_len = NLMSG_LENGTH(len + 1);
    return sendto(fd, &message, message.header.nlmsg_len, 0,
                  (struct sockaddr *)&to, sizeof to) > 0;
}

static void send_event(int fd, const char *subsystem) {
    assert(try_event(fd, subsystem));
}

/* Cancels itself in an extra call, when its next read is with the kernel. */
static bool changed_twice(sw_io *io, void *data) {
    struct state *s = data;

    if (++s->changes == 2) {
        sw_io_cancel(io, s->id);
    }
    return false;
}

/* In a child with its own user and network namespace, where it may send events
 * and no real ones arrive. */
static int devices_child(void) {
    struct state power = { 0 }, any = { 0 };
    sw_io io = { .loop = &loop, .state = &power };
    sw_io any_io = { .loop = &loop, .state = &any };

    if (unshare(CLONE_NEWUSER | CLONE_NEWNET) < 0) {
        return 77;
    }
    int fd =
        socket(AF_NETLINK, SOCK_DGRAM | SOCK_CLOEXEC, NETLINK_KOBJECT_UEVENT);
    assert(fd >= 0);
    /* Ubuntu's AppArmor allows the namespace but not its capabilities.
     * Nothing is watching yet, so this event goes nowhere. */
    if (!try_event(fd, "probe")) {
        assert(errno == EPERM);
        close(fd);
        return 77;
    }
    assert(io_loop_open(&loop) == 0 && pipe2(display, O_CLOEXEC) == 0);
    int id = sw_io_watch_devices(&io, "power_supply", changed);
    assert(id && sw_io_watch_devices(&any_io, NULL, changed));
    assert(!run(&any.changes, 1, 30));

    send_event(fd, "power_supply");
    /* The event, then four more calls for readings that change late. */
    assert(run(&power.changes, 1, 5000));
    assert(run(&power.changes, 5, 5000) && run(&any.changes, 5, 5000));
    assert(!run(&power.changes, 6, 300) && any.changes == 5);
    /* Other subsystems, including ones that share a prefix. */
    send_event(fd, "usb");
    send_event(fd, "power");
    send_event(fd, "power_supply2");
    assert(run(&any.changes, 8, 5000) && power.changes == 5);

    /* A burst that overflows the socket is reported, and the watch
     * survives it. */
    for (int i = 0; i < 5000; i++) {
        send_event(fd, "usb");
    }
    assert(run(&power.changes, 6, 5000));
    run(&any.changes, 100000, 600);
    int before = power.changes;
    send_event(fd, "power_supply");
    assert(run(&power.changes, before + 1, 5000));

    sw_io_cancel(&io, id);
    struct state once = { 0 };
    sw_io once_io = { .loop = &loop, .state = &once };
    once.id = sw_io_watch_devices(&once_io, "power_supply", changed_twice);
    assert(once.id && !run(&once.changes, 1, 30));
    send_event(fd, "power_supply");
    assert(run(&once.changes, 2, 5000) && !run(&once.changes, 3, 100));
    assert(!io_active(&once_io, once.id));
    io_loop_close(&loop);
    close(fd);
    return 0;
}

static void test_devices(void) {
    int status;
    pid_t child = fork();

    assert(child >= 0);
    if (!child) {
        exit(devices_child());
    }
    assert(waitpid(child, &status, 0) == child && WIFEXITED(status));
    if (WEXITSTATUS(status) == 77) {
        puts("io-test: no usable user namespaces here; skipped device events");
    } else {
        assert(WEXITSTATUS(status) == 0);
    }
}

struct job {
    void (*run)(void *arg);
    void *arg;
};

static void *do_job(void *data) {
    struct job *job = data;

    job->run(job->arg);
    return NULL;
}

static void elsewhere(void *data, void (*run)(void *arg), void *arg) {
    struct job job = { run, arg };
    pthread_t thread;

    ++*(int *)data;
    assert(pthread_create(&thread, NULL, do_job, &job) == 0);
    assert(pthread_join(thread, NULL) == 0);
}

static void test_scopes(void) {
    struct state outer = { 0 }, inner = { 0 };
    sw_io io = { .loop = &loop, .state = &outer };
    int calls = 0, fds[2];
    sw_io *scope = sw_io_open(&io, &inner, elsewhere, &calls);

    assert(scope && pipe2(fds, O_CLOEXEC) == 0);
    int id = sw_io_every(&io, 10, tick);
    assert(sw_io_every(scope, 10, tick));
    assert(sw_io_read(scope, fds[0], inner.buf, sizeof inner.buf, got));
    assert(run(&inner.ticks, 2, 5000) && calls >= 2);
    assert(!pthread_equal(inner.thread, pthread_self()));
    assert(pthread_equal(outer.thread, pthread_self()));

    /* Closing a scope leaves the others running. */
    sw_io_close(scope);
    int ticks = inner.ticks;
    assert(write(fds[1], "x", 1) == 1);
    assert(run(&outer.ticks, outer.ticks + 2, 5000));
    assert(inner.ticks == ticks && !inner.reads);
    sw_io_cancel(&io, id);
    assert(!loop.ops);
    close(fds[0]);
    close(fds[1]);
    /* Closing the loop frees an open scope and its events. */
    assert(sw_io_every(sw_io_open(&io, &inner, NULL, NULL), 10, tick));
}

static void test_display(void) {
    bool ready;
    char byte;

    /* Leftover input is reported again, like poll(). */
    assert(write(display[1], "ab", 2) == 2);
    for (int i = 0; i < 2; i++) {
        int64_t end = io_now() + 5000;
        do {
            assert(io_wait(&loop, display[0], 1000, &ready) == 0);
        } while (!ready && io_now() < end);
        assert(ready && read(display[0], &byte, 1) == 1);
    }
    assert(io_wait(&loop, display[0], 0, &ready) == 0 && !ready);
}

/* Deferred work, scopes and their cleanups. trace gets one letter per call. */
static char trace[256];

static void mark(char c) {
    size_t n = strlen(trace);

    assert(n + 1 < sizeof trace);
    trace[n] = c;
    trace[n + 1] = 0;
}

static void clear(void) {
    memset(trace, 0, sizeof trace);
}

static bool mark_a(sw_io *io, void *data) {
    (void)io;
    (void)data;
    mark('a');
    return false;
}

static bool mark_b(sw_io *io, void *data) {
    (void)io;
    (void)data;
    mark('b');
    return true;
}

/* Two producers that never finish. */
static bool again_x(sw_io *io, void *data) {
    (void)data;
    mark('x');
    assert(sw_io_defer(io, again_x));
    return false;
}

static bool again_y(sw_io *io, void *data) {
    (void)data;
    mark('y');
    assert(sw_io_defer(io, again_y));
    return false;
}

static bool slow(sw_io *io, void *data) {
    (void)io;
    (void)data;
    mark('s');
    usleep(5000);
    return false;
}

static bool start_timer(sw_io *io, void *data) {
    (void)data;
    mark('t');
    assert(sw_io_every(io, 60000, mark_a) && sw_io_after(io, 0, mark_b));
    return false;
}

static void cleanup_1(void *data) {
    assert(data);
    mark('1');
}

static void cleanup_2(void *data) {
    assert(data);
    mark('2');
}

static void release_scope(sw_io *io) {
    (void)io;
    mark('r');
}

static void detach_scope(sw_io *io) {
    (void)io;
    mark('d');
}

/* Without a ring, so nothing here depends on timing but the slow callback. */
static void test_defer(void) {
    struct io_loop l = { 0 };
    int state = 0;
    sw_io io = { .loop = &l, .state = &state };

    clear();
    assert(sw_io_state(&io) == &state);
    assert(!sw_io_after(&io, -1, mark_a) && !l.ops);
    assert(sw_io_defer(&io, mark_a) && sw_io_after(&io, 0, mark_b));
    int id = sw_io_defer(&io, mark_a);
    sw_io_cancel(&io, id);
    assert(io_dispatch(&l) && !strcmp(trace, "ab") && !l.ops);
    assert(!io_dispatch(&l));

    /* Each producer gets one call a turn, and timers aren't starved. */
    clear();
    assert(sw_io_defer(&io, again_x) && sw_io_defer(&io, again_y));
    assert(sw_io_every(&io, 60000, mark_a));
    io_dispatch(&l);
    assert(!strcmp(trace, "axy"));
    io_dispatch(&l);
    io_dispatch(&l);
    assert(!strcmp(trace, "axyxyxy"));
    io_loop_close(&l);

    /* Work past the budget stays ahead of what was added since. */
    io = (sw_io){ .loop = &l, .state = &state };
    clear();
    assert(sw_io_defer(&io, slow) && sw_io_defer(&io, slow));
    assert(sw_io_defer(&io, mark_a));
    io_dispatch(&l);
    assert(!strcmp(trace, "s") && sw_io_defer(&io, mark_b));
    io_dispatch(&l);
    io_dispatch(&l);
    assert(!strcmp(trace, "ssab") && !l.ops);

    /* A repeating timer from a callback runs before the next draw, deferred
     * work on the next turn. */
    clear();
    assert(sw_io_defer(&io, start_timer));
    io_dispatch(&l);
    assert(!strcmp(trace, "t") || !strcmp(trace, "ta"));
    io_dispatch(&l);
    assert(!strcmp(trace, "tab"));
    io_loop_close(&l);

    /* Shots don't wait, and run each once per tick. */
    io = (sw_io){ .loop = &l, .state = &state };
    clear();
    assert(sw_io_after(&io, 60000, mark_a) && !io_dispatch(&l));
    assert(!trace[0] && !io_tick(&l) && !strcmp(trace, "a") && !l.ops);
    clear();
    assert(sw_io_defer(&io, again_x));
    io_tick(&l);
    io_tick(&l);
    assert(!strcmp(trace, "xx"));

    /* Cleanups run last to first, also for the app's own scope. */
    clear();
    sw_io_cleanup(&io, cleanup_1);
    sw_io_cleanup(&io, cleanup_2);
    io_loop_close(&l);
    assert(!strcmp(trace, "21"));
}

static bool retire_self(sw_io *io, void *data) {
    (void)data;
    mark('!');
    io_retire(io);
    io_retire(io);
    assert(!sw_io_defer(io, mark_a) && !sw_io_every(io, 1, mark_a));
    assert(!io_child(io, NULL));
    /* Opened after the run was cancelled, but still to be closed. */
    sw_io_cleanup(io, cleanup_1);
    assert(!strchr(trace, '1'));
    return false;
}

static void test_retire(void) {
    struct io_loop l = { 0 };
    int state = 0;
    sw_io io = { .loop = &l, .state = &state };

    clear();
    sw_io *child = io_child(&io, &state);
    child->detach = detach_scope;
    child->release = release_scope;
    sw_io *inner = io_child(child, &state);
    sw_io_cleanup(child, cleanup_1);
    sw_io_cleanup(inner, cleanup_2);
    assert(sw_io_defer(inner, mark_a) && sw_io_every(child, 1, mark_a));
    assert(sw_io_defer(&io, mark_b));
    io_retire(child);
    /* Detached at once; the rest waits for the loop. */
    assert(!strcmp(trace, "d"));
    io_dispatch(&l);
    assert(!strcmp(trace, "db21r") && !l.scopes && !l.ops);

    clear();
    child = io_child(&io, &state);
    child->release = release_scope;
    assert(sw_io_defer(child, retire_self) && sw_io_defer(child, mark_a));
    io_dispatch(&l);
    assert(!strcmp(trace, "!1r") && !l.scopes && !l.ops);

    /* Closing the loop finishes what is still open. */
    clear();
    child = io_child(&io, &state);
    sw_io_cleanup(&io, cleanup_1);
    sw_io_cleanup(child, cleanup_2);
    assert(sw_io_defer(child, mark_a));
    io_loop_close(&l);
    assert(!strcmp(trace, "21"));
}

/* Turns of the real loop, until every scope has gone. */
static void settle_scopes(void) {
    int64_t end = io_now() + 5000;
    bool ready;

    while (loop.scopes && io_now() < end) {
        assert(io_wait(&loop, display[0], 1000, &ready) == 0);
        io_dispatch(&loop);
    }
    assert(!loop.scopes);
}

static bool marked_read(sw_io *io, void *data, ptrdiff_t n) {
    (void)io;
    (void)data;
    (void)n;
    mark('R');
    return false;
}

/* The scope owns its buffer and descriptor, so either being released early
 * would show up in ASan or as a failed close. */
struct owned {
    int fd;
    char buf[16];
};

static void close_owned(void *data) {
    struct owned *o = data;

    assert(close(o->fd) == 0);
    mark('c');
}

static void free_owned(sw_io *io) {
    free(io->state);
    mark('r');
}

static sw_io *open_owned(sw_io *parent, int fds[2], int flags) {
    struct owned *o = calloc(1, sizeof *o);

    assert(o && pipe2(fds, O_CLOEXEC | flags) == 0);
    o->fd = fds[0];
    sw_io *io = io_child(parent, o);
    assert(io);
    io->release = free_owned;
    sw_io_cleanup(io, close_owned);
    assert(sw_io_read(io, o->fd, o->buf, sizeof o->buf, marked_read));
    return io;
}

static void test_retire_reads(int flags) {
    int fds[2];
    int state = 0;
    bool ready;
    sw_io io = { .loop = &loop, .state = &state };

    /* Never submitted. */
    clear();
    io_retire(open_owned(&io, fds, flags));
    settle_scopes();
    assert(!strcmp(trace, "cr"));
    close(fds[1]);

    /* With the kernel. Data that comes after isn't delivered. */
    clear();
    sw_io *child = open_owned(&io, fds, flags);
    for (int i = 0; i < 3; i++) {
        assert(io_wait(&loop, display[0], 5, &ready) == 0);
        io_dispatch(&loop);
    }
    io_retire(child);
    assert(!trace[0] && write(fds[1], "late", 4) == 4);
    settle_scopes();
    assert(!strcmp(trace, "cr") && !loop.ops);
    close(fds[1]);

    /* Completed, but not delivered yet. */
    clear();
    child = open_owned(&io, fds, flags);
    assert(write(fds[1], "x", 1) == 1);
    for (int i = 0; i < 3; i++) {
        assert(io_wait(&loop, display[0], 5, &ready) == 0);
    }
    io_retire(child);
    settle_scopes();
    assert(!strcmp(trace, "cr"));
    close(fds[1]);

    /* More than the ring has room for, some of them closed by force. */
    enum { MANY = 100 };
    static int all[MANY][2];
    sw_io *scopes[MANY];
    clear();
    for (int i = 0; i < MANY; i++) {
        scopes[i] = open_owned(&io, all[i], flags);
    }
    for (int i = 0; i < 10; i++) {
        assert(io_wait(&loop, display[0], 1, &ready) == 0);
        io_dispatch(&loop);
    }
    for (int i = 0; i < MANY; i++) {
        if (i % 3) {
            io_retire(scopes[i]);
        } else {
            sw_io_close(scopes[i]);
        }
    }
    settle_scopes();
    assert(strlen(trace) == 2 * MANY && !strchr(trace, 'R') && !loop.ops);
    for (int i = 0; i < MANY; i++) {
        close(all[i][1]);
    }

    /* Shutting down with reads both active and on their way out. */
    clear();
    child = open_owned(&io, fds, flags);
    int other[2];
    open_owned(&io, other, flags);
    assert(io_wait(&loop, display[0], 5, &ready) == 0);
    io_dispatch(&loop);
    io_retire(child);
    io_loop_close(&loop);
    assert(!strcmp(trace, "crcr"));
    close(fds[1]);
    close(other[1]);
    assert(io_loop_open(&loop) == 0);
}

/* An idle loop sleeps, and one with a listener wakes for it. */
struct source {
    int fd, calls, backlog, id;
};

static bool source_ready(sw_io *io, void *data) {
    struct source *s = data;
    char byte;

    s->calls++;
    while (read(s->fd, &byte, 1) == 1) {
    }
    if (s->backlog) {
        s->backlog--;
        io_again(io, s->id);
    }
    return false;
}

static void source_gone(void *data) {
    (void)data;
    mark('g');
}

static void test_source(void) {
    struct source s = { 0 };
    int state = 0, fds[2];
    sw_io io = { .loop = &loop, .state = &state };

    clear();
    assert(pipe2(fds, O_CLOEXEC | O_NONBLOCK) == 0);
    s.fd = fds[0];
    s.id = io_source(&io, &s, fds[0], 0, source_ready, source_gone);
    assert(s.id && io_active(&io, s.id));
    assert(!run(&s.calls, 1, 30));
    assert(write(fds[1], "x", 1) == 1 && run(&s.calls, 1, 5000));
    assert(!run(&s.calls, 2, 30));
    /* Asked for with nothing to read: three more calls, then quiet. */
    s.backlog = 3;
    assert(write(fds[1], "x", 1) == 1 && run(&s.calls, 5, 5000));
    assert(!run(&s.calls, 6, 30) && !trace[0]);
    sw_io_cancel(&io, s.id);
    assert(!strcmp(trace, "g") && !loop.ops && !io_active(&io, s.id));
    close(fds[1]);

    /* Before the first wait, for messages that are already there. */
    assert(pipe2(fds, O_CLOEXEC | O_NONBLOCK) == 0);
    s = (struct source){ .fd = fds[0] };
    s.id = io_source(&io, &s, fds[0], 0, source_ready, source_gone);
    io_again(&io, s.id);
    assert(run(&s.calls, 1, 5000));
    assert(write(fds[1], "x", 1) == 1 && run(&s.calls, 2, 5000));
    sw_io_cancel(&io, s.id);
    close(fds[1]);
}

static bool spin(sw_io *io, void *data) {
    ((struct state *)data)->ticks++;
    return !sw_io_defer(io, spin);
}

/* Timers and reads get their turn beside work that never ends. */
static void test_fairness(void) {
    struct state s = { 0 }, producer = { 0 };
    sw_io io = { .loop = &loop, .state = &s };
    int fds[2];

    assert(pipe2(fds, O_CLOEXEC) == 0);
    s.fd = fds[0];
    sw_io *busy = io_child(&io, &producer);
    assert(sw_io_defer(busy, spin) && sw_io_defer(busy, spin));
    assert(sw_io_every(&io, 5, tick));
    assert(sw_io_read(&io, s.fd, s.buf, sizeof s.buf, got));
    assert(run(&s.ticks, 5, 5000) && producer.ticks > 10);
    assert(write(fds[1], "hello", 5) == 5 && run(&s.reads, 1, 5000));
    io_retire(busy);
    int before = producer.ticks;
    assert(run(&s.ticks, s.ticks + 2, 5000) && producer.ticks == before);
    settle_scopes();
    /* Nothing left to do but wait for the timer. */
    int turns = 0;
    int64_t end = io_now() + 100;
    bool ready;
    while (io_now() < end) {
        assert(io_wait(&loop, display[0], end - io_now(), &ready) == 0);
        io_dispatch(&loop);
        turns++;
    }
    assert(turns < 60);
    io_loop_close(&loop);
    assert(io_loop_open(&loop) == 0);
    close(fds[0]);
    close(fds[1]);
}

int main(void) {
    char dir[] = "/tmp/swan-io-test-XXXXXX";

    /* What starts us may ignore it, as GitHub's runner does, and we inherit
     * that. */
    signal(SIGPIPE, SIG_DFL);
    test_ticks();
    test_defer();
    test_retire();
    int error = io_loop_open(&loop);
    if (error) {
        printf("io-test: no io_uring here (%s); tested timers only\n",
               strerror(-error));
        return 0;
    }
    io_loop_close(&loop);
    test_devices();
    assert(io_loop_open(&loop) == 0);
    assert(mkdtemp(dir) && chdir(dir) == 0);
    assert(pipe2(display, O_CLOEXEC) == 0);
    test_timers();
    test_reads(0);
    test_reads(O_NONBLOCK);
    test_writes(0);
    test_writes(O_NONBLOCK);
    test_broken_pipe_choice();
    test_many();
    test_watch();
    test_display();
    test_scopes();
    io_loop_close(&loop);
    assert(io_loop_open(&loop) == 0);
    test_retire_reads(0);
    test_retire_reads(O_NONBLOCK);
    test_source();
    test_fairness();
    io_loop_close(&loop);
    unlink("file");
    unlink("other");
    unlink("watched");
    unlink("folder/entry");
    rmdir("folder");
    assert(chdir("/") == 0 && rmdir(dir) == 0);
    puts("io-test: ok");
    return 0;
}
