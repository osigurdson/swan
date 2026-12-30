/* The event loop's sources: timers, reads and watched files, on io_uring.
 *
 * Public calls only record what the app wants. io_wait submits it and
 * collects completions, and io_dispatch runs the callbacks, so app code never
 * runs while the loop is looking at the ring. */
#define _GNU_SOURCE
#include "io.h"
#include <errno.h>
#include <limits.h>
#include <linux/netlink.h>
#include <poll.h>
#include <stdlib.h>
#include <string.h>
#include <sys/inotify.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

enum { RING_ENTRIES = 32, WATCH_BUFFER = 4096 };

/* Drivers can update a device's readings after reporting it: a battery's
 * status often changes half a second after its last event. So device watches
 * call back again this long after an event, each delay following the last. */
#ifndef SETTLE_MS
#define SETTLE_MS 250
#endif
static const int settle[] = { SETTLE_MS, 2 * SETTLE_MS, 4 * SETTLE_MS,
                              6 * SETTLE_MS };
enum { SETTLE_COUNT = sizeof settle / sizeof settle[0] };

enum op_stage {
    OP_READ,    /* a read to submit */
    OP_POLL,    /* a nonblocking fd had no data: a poll to submit */
    OP_READING, /* with the kernel */
    OP_POLLING,
    OP_DONE, /* finished, callback not run yet */
    OP_TIMER,
};

struct io_op {
    struct io_op *next;
    sw_io *io;
    int id;
    enum op_stage stage;
    bool running, cancelled, ticked;

    bool (*fn)(sw_io *io, void *state);
    bool (*read_fn)(sw_io *io, void *state, ptrdiff_t n);

    /* Timers, and the extra calls of a device watch. */
    int ms;
    int64_t due;
    bool settles;
    int settling; /* extra calls still to make */

    /* Reads. */
    int fd;
    void *buf;
    size_t len;
    int result;

    /* Watches read their own inotify fd or netlink socket. A function pointer,
     * so apps that never watch a file don't link this. */
    bool (*changed)(const struct io_op *op);
    char *name; /* the entry or subsystem to look for, or NULL for any */
    _Alignas(struct inotify_event) char events[];
};

int64_t io_now(void) {
    struct timespec ts;

    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

int io_loop_open(struct io_loop *loop) {
    int error = io_uring_queue_init(RING_ENTRIES, &loop->ring, 0);

    if (error < 0) {
        return error;
    }
    /* Linux 5.11: waiting with a timeout, without a timeout request. */
    if (!(loop->ring.features & IORING_FEAT_EXT_ARG)) {
        io_uring_queue_exit(&loop->ring);
        return -ENOSYS;
    }
    loop->open = true;
    return 0;
}

/* Operations. */

static struct io_op *op_new(sw_io *io, enum op_stage stage, size_t extra) {
    struct io_loop *loop = io->loop;
    struct io_op *op = calloc(1, sizeof *op + extra);

    if (!op) {
        return NULL;
    }
    loop->last_id = loop->last_id == INT_MAX ? 1 : loop->last_id + 1;
    op->id = loop->last_id;
    op->io = io;
    op->stage = stage;
    op->fd = -1;
    struct io_op **end = &loop->ops;
    while (*end) {
        end = &(*end)->next;
    }
    *end = op;
    return op;
}

static void op_free(struct io_loop *loop, struct io_op *op) {
    struct io_op **at = &loop->ops;

    while (*at != op) {
        at = &(*at)->next;
    }
    *at = op->next;
    if (op->changed) {
        close(op->fd);
    }
    free(op->name);
    free(op);
}

static struct io_uring_sqe *get_sqe(struct io_loop *loop) {
    struct io_uring_sqe *sqe = io_uring_get_sqe(&loop->ring);

    if (!sqe) {
        io_uring_submit(&loop->ring);
        sqe = io_uring_get_sqe(&loop->ring);
    }
    return sqe;
}

/* Collect completions. Callbacks run later, from io_dispatch. */
static void reap(struct io_loop *loop) {
    struct io_uring_cqe *cqe;

    while (io_uring_peek_cqe(&loop->ring, &cqe) == 0) {
        void *data = io_uring_cqe_get_data(cqe);
        int result = cqe->res;
        io_uring_cqe_seen(&loop->ring, cqe);
        if (data == loop) {
            loop->display_armed = false;
            loop->display_ready = true;
            continue;
        }
        struct io_op *op = data;
        if (!op) {
            continue; /* a cancel request */
        }
        if (op->stage == OP_POLLING && result >= 0) {
            op->stage = OP_READ;
        } else if (op->stage == OP_READING && result == -EAGAIN) {
            op->stage = OP_POLL;
        } else if (result == -EINTR) {
            op->stage = OP_READ;
        } else {
            op->result = result;
            op->stage = OP_DONE;
        }
    }
}

/* Take the operation back from the kernel, so its buffer is free again. */
static bool op_stop(struct io_loop *loop, struct io_op *op) {
    if (op->stage != OP_READING && op->stage != OP_POLLING) {
        return true;
    }
    struct io_uring_sqe *sqe = get_sqe(loop);
    if (sqe) {
        io_uring_prep_cancel(sqe, op, 0);
        io_uring_sqe_set_data(sqe, NULL);
    }
    while (op->stage == OP_READING || op->stage == OP_POLLING) {
        int error = io_uring_submit_and_wait(&loop->ring, 1);
        if (error < 0 && error != -EINTR && error != -EAGAIN &&
            error != -EBUSY) {
            return false;
        }
        reap(loop);
    }
    return true;
}

static void op_cancel(struct io_loop *loop, struct io_op *op) {
    if (op->running) {
        op->cancelled = true; /* freed when its callback returns */
    } else if (op_stop(loop, op)) {
        op_free(loop, op);
    }
}

void io_loop_close(struct io_loop *loop) {
    if (loop->keep_close) {
        loop->keep_close(loop, NULL);
    }
    while (loop->ops) {
        struct io_op *op = loop->ops;
        if (!op_stop(loop, op)) {
            break; /* the ring is broken; closing it is all we can do */
        }
        op_free(loop, op);
    }
    while (loop->scopes) {
        sw_io *next = loop->scopes->next;
        free(loop->scopes);
        loop->scopes = next;
    }
    if (loop->open) {
        io_uring_queue_exit(&loop->ring);
    }
    *loop = (struct io_loop){ 0 };
}

/* Waiting. */

static bool submit_reads(struct io_loop *loop) {
    for (struct io_op *op = loop->ops; op; op = op->next) {
        if (op->stage != OP_READ && op->stage != OP_POLL) {
            continue;
        }
        struct io_uring_sqe *sqe = get_sqe(loop);
        if (!sqe) {
            return false;
        }
        if (op->stage == OP_READ) {
            /* Offset -1 is the file's own position, like read(). */
            io_uring_prep_read(sqe, op->fd, op->buf, (unsigned)op->len,
                               (uint64_t)-1);
            op->stage = OP_READING;
        } else {
            io_uring_prep_poll_add(sqe, op->fd, POLLIN);
            op->stage = OP_POLLING;
        }
        io_uring_sqe_set_data(sqe, op);
    }
    return true;
}

int io_wait(struct io_loop *loop, int display_fd, int64_t wake, bool *display) {
    if (loop->keep_check) {
        loop->keep_check(loop);
    }
    /* One shot, armed again after each read, so leftover input completes
     * it straight away. */
    if (!loop->display_armed && !loop->display_ready) {
        struct io_uring_sqe *sqe = get_sqe(loop);
        if (sqe) {
            io_uring_prep_poll_add(sqe, display_fd, POLLIN);
            io_uring_sqe_set_data(sqe, loop);
            loop->display_armed = true;
        }
    }
    /* With no room in the queue, submit what fits and come back. */
    if (!submit_reads(loop) || !loop->display_armed) {
        wake = 0;
    }
    int64_t now = io_now();
    if (loop->keep_at) {
        int64_t left = loop->keep_at > now ? loop->keep_at - now : 0;
        if (wake < 0 || left < wake) {
            wake = left;
        }
    }
    for (struct io_op *op = loop->ops; op; op = op->next) {
        if (op->stage == OP_DONE) {
            wake = 0;
        } else if (op->stage == OP_TIMER || op->settling) {
            int64_t left = op->due > now ? op->due - now : 0;
            if (wake < 0 || left < wake) {
                wake = left;
            }
        }
    }

    struct __kernel_timespec ts = {
        .tv_sec = wake / 1000,
        .tv_nsec = wake % 1000 * 1000000,
    };
    struct io_uring_cqe *cqe;
    int error = io_uring_submit_and_wait_timeout(&loop->ring, &cqe, 1,
                                                 wake < 0 ? NULL : &ts, NULL);
    reap(loop);
    *display = loop->display_ready;
    loop->display_ready = false;
    if (error < 0 && error != -ETIME && error != -EINTR && error != -EAGAIN &&
        error != -EBUSY) {
        return error;
    }
    return 0;
}

/* Callbacks. */

struct call {
    struct io_op *op;
    bool redraw;
};

static void call_run(void *arg) {
    struct call *call = arg;
    struct io_op *op = call->op;

    call->redraw = op->read_fn ? op->read_fn(op->io, op->io->state, op->result)
                               : op->fn(op->io, op->io->state);
}

/* again: an extra call, not a completion. */
static bool op_run(struct io_loop *loop, struct io_op *op, bool again) {
    struct call call = { .op = op };
    bool run = true;
    /* A read finishes once. A failed watch reports it, then stops too. */
    bool last = !again && (op->read_fn || (op->changed && op->result <= 0 &&
                                           op->result != -ENOBUFS));

    if (again) {
        op->settling--;
    } else if (op->changed && !last) {
        run = op->changed(op);
        op->stage = OP_READ;
        if (run && op->settles) {
            op->settling = SETTLE_COUNT;
        }
    }
    if (op->settling && run) {
        op->due = io_now() + settle[SETTLE_COUNT - op->settling];
    }
    op->running = true;
    if (run && op->io->call) {
        op->io->call(op->io->data, call_run, &call);
    } else if (run) {
        call_run(&call);
    }
    op->running = false;
    if (last || op->cancelled) {
        op_free(loop, op);
    }
    return call.redraw;
}

bool io_dispatch(struct io_loop *loop) {
    bool redraw = false;
    int64_t now = io_now();

    /* Callbacks can add and cancel operations, so look again from the
     * start after each. Every pass uses up one completion or deadline. */
    for (struct io_op *op = loop->ops; op;) {
        bool again = false;
        if (op->stage == OP_TIMER && op->due <= now) {
            /* Keep to the schedule, but after falling behind (a
             * slow callback, or the machine slept) don't catch up
             * with a burst of calls. */
            op->due += op->ms;
            if (op->due <= now) {
                op->due = now + op->ms;
            }
        } else if (op->stage != OP_DONE) {
            if (!op->settling || op->due > now) {
                op = op->next;
                continue;
            }
            again = true;
        }
        redraw |= op_run(loop, op, again);
        op = loop->ops;
    }
    return redraw;
}

bool io_tick(struct io_loop *loop) {
    bool redraw = false;

    for (struct io_op *op = loop->ops; op; op = op->next) {
        op->ticked = false;
    }
    for (struct io_op *op = loop->ops; op;) {
        if (op->stage != OP_TIMER || op->ticked) {
            op = op->next;
            continue;
        }
        op->ticked = true;
        redraw |= op_run(loop, op, false);
        op = loop->ops;
    }
    return redraw;
}

/* The public calls. */

int sw_io_every(sw_io *io, int ms, bool (*fn)(sw_io *io, void *state)) {
    struct io_op *op = op_new(io, OP_TIMER, 0);

    if (!op) {
        return 0;
    }
    op->ms = ms > 0 ? ms : 1;
    op->fn = fn;
    return op->id;
}

int sw_io_read(sw_io *io, int fd, void *buf, size_t len,
               bool (*fn)(sw_io *io, void *state, ptrdiff_t n)) {
    struct io_op *op = op_new(io, OP_READ, 0);

    if (!op) {
        return 0;
    }
    op->fd = fd;
    op->buf = buf;
    op->len = len < INT_MAX ? len : INT_MAX;
    op->read_fn = fn;
    return op->id;
}

static bool watch_changed(const struct io_op *op) {
    for (int at = 0; at < op->result;) {
        const struct inotify_event *event = (const void *)(op->events + at);
        if (!op->name || event->mask & (IN_Q_OVERFLOW | IN_IGNORED) ||
            (event->len && !strcmp(event->name, op->name))) {
            return true;
        }
        at += (int)(sizeof *event + event->len);
    }
    return false;
}

int sw_io_watch(sw_io *io, const char *path,
                bool (*fn)(sw_io *io, void *state)) {
    struct stat st;
    char *dir = *path ? strdup(path) : NULL, *name = NULL;

    if (!dir) {
        return 0;
    }
    /* Watch a file through its folder: programs often save by renaming a
     * new file over the old one, and the file may not exist yet. */
    if (stat(path, &st) < 0 || !S_ISDIR(st.st_mode)) {
        char *slash = strrchr(dir, '/');
        name = strdup(slash ? slash + 1 : path);
        if (!name) {
            free(dir);
            return 0;
        }
        strcpy(slash == dir ? dir + 1 : slash ? slash : dir, slash ? "" : ".");
    }
    int fd = inotify_init1(IN_CLOEXEC);
    struct io_op *op = NULL;
    if (fd >= 0 &&
        inotify_add_watch(fd, dir,
                          IN_MODIFY | IN_CLOSE_WRITE | IN_CREATE | IN_DELETE |
                              IN_MOVED_FROM | IN_MOVED_TO | IN_ONLYDIR) >= 0) {
        op = op_new(io, OP_READ, WATCH_BUFFER);
    }
    free(dir);
    if (!op) {
        free(name);
        if (fd >= 0) {
            close(fd);
        }
        return 0;
    }
    op->fd = fd;
    op->buf = op->events;
    op->len = WATCH_BUFFER;
    op->name = name;
    op->changed = watch_changed;
    op->fn = fn;
    return op->id;
}

/* A device event is one datagram: "add@/devices/...", then KEY=value strings,
 * each ending in a NUL. */
static bool device_changed(const struct io_op *op) {
    static const char key[] = "SUBSYSTEM=";

    /* ENOBUFS: events came faster than we read them, so any may be lost. */
    if (!op->name || op->result < 0) {
        return true;
    }
    const char *at = op->events, *end = at + op->result;
    while (at < end) {
        size_t len = strnlen(at, (size_t)(end - at));
        if (len == sizeof key - 1 + strlen(op->name) &&
            !memcmp(at, key, sizeof key - 1) &&
            !memcmp(at + sizeof key - 1, op->name, strlen(op->name))) {
            return true;
        }
        at += len + 1;
    }
    return false;
}

int sw_io_watch_devices(sw_io *io, const char *subsystem,
                        bool (*fn)(sw_io *io, void *state)) {
    /* Group 1 is the kernel's own events; udev repeats them on group 2.
     * Only root can send to it, so the sender needs no check. */
    struct sockaddr_nl address = { .nl_family = AF_NETLINK, .nl_groups = 1 };
    char *name = subsystem ? strdup(subsystem) : NULL;
    int fd =
        socket(AF_NETLINK, SOCK_DGRAM | SOCK_CLOEXEC, NETLINK_KOBJECT_UEVENT);
    struct io_op *op = NULL;

    if (fd >= 0 && (name || !subsystem) &&
        bind(fd, (struct sockaddr *)&address, sizeof address) == 0) {
        op = op_new(io, OP_READ, WATCH_BUFFER);
    }
    if (!op) {
        free(name);
        if (fd >= 0) {
            close(fd);
        }
        return 0;
    }
    op->fd = fd;
    op->buf = op->events;
    op->len = WATCH_BUFFER;
    op->name = name;
    op->changed = device_changed;
    op->settles = true;
    op->fn = fn;
    return op->id;
}

void sw_io_cancel(sw_io *io, int id) {
    for (struct io_op *op = io->loop->ops; op; op = op->next) {
        if (op->id == id && op->io == io) {
            op_cancel(io->loop, op);
            return;
        }
    }
}

#ifdef SWAN_BACKDROP
sw_io *sw_io_open(sw_io *parent, void *state,
                  void (*call)(void *data, void (*run)(void *arg), void *arg),
                  void *data) {
    sw_io *io = malloc(sizeof *io);

    if (!io) {
        return NULL;
    }
    *io = (sw_io){ .loop = parent->loop,
                   .state = state,
                   .call = call,
                   .data = data,
                   .next = parent->loop->scopes };
    parent->loop->scopes = io;
    return io;
}

void sw_io_close(sw_io *io) {
    struct io_loop *loop = io->loop;

    if (loop->keep_close) {
        loop->keep_close(loop, io);
    }
    for (struct io_op *op = loop->ops, *next; op; op = next) {
        next = op->next;
        if (op->io == io) {
            op_cancel(loop, op);
        }
    }
    sw_io **at = &loop->scopes;
    while (*at != io) {
        at = &(*at)->next;
    }
    *at = io->next;
    free(io);
}
#endif
