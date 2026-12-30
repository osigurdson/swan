/* Event sources on a real ring: timers, reads, watches, cancelling and the
 * scopes swan run --watch uses. Without io_uring only the timers are tested. */
#define _GNU_SOURCE
#include "io.h"
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/netlink.h>
#include <pthread.h>
#include <sched.h>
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

int main(void) {
    char dir[] = "/tmp/swan-io-test-XXXXXX";

    test_ticks();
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
    test_many();
    test_watch();
    test_display();
    test_scopes();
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
