/* The event loop's sources: timers, reads, writes and watched files, on
 * io_uring.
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
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <sys/eventfd.h>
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
    OP_READ,    /* a read or write to submit */
    OP_POLL,    /* a nonblocking fd had no data: a poll to submit */
    OP_READING, /* with the kernel */
    OP_POLLING,
    OP_DONE, /* finished, callback not run yet */
    OP_TIMER,
    OP_AFTER,
    OP_DEFER,
    OP_WORK,    /* sw_io_thread without a ring: to run in place */
    OP_WORKING, /* with a thread */
};

struct io_op {
    struct io_op *next;
    sw_io *io;
    int id;
    enum op_stage stage;
    bool running, cancelled, ticked, cancelling;
    bool stream; /* a read that goes on until the end */
    bool write;  /* buf goes to fd, until all of it is written */

    sw_thread *work;

    /* Listeners borrow a context distinct from io->state. */
    void *source;
    void (*release)(void *);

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
    size_t written; /* of a write, before what is left in buf and len */

    /* Watches read their own inotify fd or netlink socket. A function pointer,
     * so apps that never watch a file don't link this. */
    bool (*changed)(const struct io_op *op);
    char *name; /* the entry or subsystem to look for, or NULL for any */
    _Alignas(struct inotify_event) char events[];
};

/* In a screenshot the clock stands still, and goes on when it is told to. A
 * thread can look at it too. */
static _Atomic int64_t clock_stopped, clock_ahead;

static int64_t real_now(void) {
    struct timespec ts;

    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

int64_t io_now(void) {
    int64_t stopped = clock_stopped;
    return stopped ? stopped : real_now() + clock_ahead;
}

int64_t sw_now_ms(void) {
    return io_now();
}

void io_stop_clock(int64_t ms) {
    clock_stopped = ms;
    clock_ahead = 0;
}

/* It goes on while a thread's function runs, as that may wait for it. True if
 * it stood still, for clock_stop. */
static bool clock_go(void) {
    if (!clock_stopped)
        return false;
    clock_ahead = clock_stopped - real_now();
    clock_stopped = 0;
    return true;
}

static void clock_stop(bool stopped) {
    if (stopped)
        io_stop_clock(io_now());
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

static void op_push(struct io_loop *loop, struct io_op *op) {
    struct io_op **end = &loop->ops;
    while (*end) {
        end = &(*end)->next;
    }
    *end = op;
}

static struct io_op *op_new(sw_io *io, enum op_stage stage, size_t extra) {
    struct io_loop *loop = io->loop;
    if (io->closing || loop->closing) {
        return NULL;
    }
    struct io_op *op = calloc(1, sizeof *op + extra);

    if (!op) {
        return NULL;
    }
    loop->last_id = loop->last_id == INT_MAX ? 1 : loop->last_id + 1;
    op->id = loop->last_id;
    op->io = io;
    op->stage = stage;
    op->fd = -1;
    op->ticked = true; /* wait for the next dispatch */
    op_push(loop, op);
    return op;
}

static void op_unlink(struct io_loop *loop, struct io_op *op) {
    struct io_op **at = &loop->ops;

    while (*at != op) {
        at = &(*at)->next;
    }
    *at = op->next;
    op->next = NULL;
}

static void op_detach(struct io_op *op) {
    if (op->release) {
        op->release(op->source);
        op->release = NULL;
    }
}

static void op_free(struct io_loop *loop, struct io_op *op) {
    op_unlink(loop, op);
    op_detach(op);
    if (op->changed || (op->source && op->fd >= 0)) {
        close(op->fd);
    }
    free(op->name);
    if (op->work && op->work->started)
        loop->work_join(op->work); /* it has finished, so this is quick */
    /* What a cancelled run still had to tell. */
    for (struct work_note *note = op->work ? op->work->notes : NULL, *next;
         note; note = next) {
        next = note->next;
        free(note);
    }
    if (op->work)
        free(op->work->latest);
    if (op->work)
        free(op->work->hold);
    free(op->work);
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

/* A pipe or socket can take a part. False when there is more to write. */
static bool write_done(struct io_op *op, int result) {
    if (result <= 0) {
        /* Nothing at all, without an error: don't try forever. */
        op->result = !result && op->len ? -EIO : result;
        return true;
    }
    op->written += (size_t)result;
    op->buf = (char *)op->buf + result;
    op->len -= (size_t)result;
    return !op->len;
}

/* Collect completions. Callbacks run later, from io_dispatch. */
static void reap(struct io_loop *loop) {
    struct io_uring_cqe *cqe;

    while (io_uring_peek_cqe(&loop->ring, &cqe) == 0) {
        void *data = io_uring_cqe_get_data(cqe);
        int result = cqe->res;
        io_uring_cqe_seen(&loop->ring, cqe);
        if (data == &loop->work_fd) {
            eventfd_t count;
            loop->work_armed = false;
            /* Before looking at what has finished, so that none is missed. */
            eventfd_read(loop->work_fd, &count);
            continue;
        }
        if (data == loop) {
            loop->display_armed = false;
            loop->display_ready = true;
            continue;
        }
        /* The address must stay unique until both requests finish, even
         * when the read won the race with its cancellation. */
        if ((uintptr_t)data & 1) {
            struct io_op *op = (void *)((uintptr_t)data - 1);
            op->cancelling = false;
            continue;
        }
        struct io_op *op = data;
        if (op->source && result == -EINTR) {
            op->stage = OP_POLL;
        } else if (!op->source && op->stage == OP_POLLING && result >= 0) {
            op->stage = OP_READ;
        } else if (op->stage == OP_READING && result == -EAGAIN) {
            op->stage = OP_POLL;
        } else if (result == -EINTR) {
            op->stage = OP_READ;
        } else if (op->write && result != -ECANCELED) {
            op->stage = write_done(op, result) ? OP_DONE : OP_READ;
        } else {
            op->result = result;
            op->stage = OP_DONE;
        }
    }
}

static bool op_in_flight(const struct io_op *op) {
    return op->stage == OP_READING || op->stage == OP_POLLING ||
           (op->work && op->stage == OP_WORKING &&
            !atomic_load_explicit(&op->work->finished, memory_order_acquire));
}

static void work_cancel(struct io_op *op) {
    if (!op->work)
        return;
    atomic_store_explicit(&op->work->cancelled, true, memory_order_relaxed);
    if (op->work->hold)
        op->work->hold->let_go(op->work);
}

static bool op_cancel_submit(struct io_loop *loop, struct io_op *op) {
    if (op->cancelling || op->work || !op_in_flight(op))
        return true;
    struct io_uring_sqe *sqe = get_sqe(loop);
    if (!sqe)
        return false;
    io_uring_prep_cancel(sqe, op, 0);
    io_uring_sqe_set_data(sqe, (void *)((uintptr_t)op + 1));
    op->cancelling = true;
    return true;
}

/* Explicit cancellation and shutdown return borrowed buffers to the caller.
 * Task cancellation instead lets the normal loop collect both completions.
 * False if the ring is broken: the operation then stays, as the kernel might
 * still use it. */
static bool op_cancel(struct io_loop *loop, struct io_op *op) {
    op->cancelled = true;
    if (op->running)
        return true; /* freed when its callback returns */
    if (op->stage == OP_WORKING) {
        work_cancel(op);
        loop->work_join(op->work);
    }
    while (op_in_flight(op) || op->cancelling) {
        bool submitted = op_cancel_submit(loop, op);
        int error = io_uring_submit_and_wait(&loop->ring, submitted ? 1 : 0);
        if (error < 0 && error != -EINTR && error != -EAGAIN &&
            error != -EBUSY) {
            return false;
        }
        reap(loop);
    }
    op_free(loop, op);
    return true;
}

/* Scopes. */

struct io_cleanup {
    struct io_cleanup *next;
    void (*fn)(void *state);
};

void *sw_io_state(sw_io *io) {
    return io->state;
}

/* Also while closing: a callback can open a file after its notification
 * cancelled the run, and the scope only ends once that callback returns. */
void sw_io_cleanup(sw_io *io, void (*fn)(void *state)) {
    struct io_cleanup *c = malloc(sizeof *c);
    if (!c)
        abort();
    if (!io->parent && !io->cleanups) {
        io->next = io->loop->roots;
        io->loop->roots = io;
    }
    *c = (struct io_cleanup){ .next = io->cleanups, .fn = fn };
    io->cleanups = c;
}

static void scope_cleanup(void *data) {
    sw_io *io = data;
    while (io->cleanups) {
        struct io_cleanup *c = io->cleanups;
        io->cleanups = c->next;
        c->fn(io->state);
        free(c);
    }
    if (io->release)
        io->release(io);
}

static void scope_finish(sw_io *io) {
    if (io->cleanups && io->call)
        io->call(io->data, scope_cleanup, io);
    else
        scope_cleanup(io);
}

sw_io *io_child(sw_io *parent, void *state) {
    if (parent->closing || parent->loop->closing)
        return NULL;
    sw_io *io = malloc(sizeof *io);
    if (io) {
        *io = (sw_io){
            .loop = parent->loop,
            .state = state,
            .call = parent->call,
            .data = parent->data,
            .next = parent->loop->scopes,
            .parent = parent,
        };
        parent->loop->scopes = io;
    }
    return io;
}

/* May be called in draw or from the scope's own callback. Never wait or
 * enter the hot module's callback trampoline from here. */
void io_retire(sw_io *io) {
    if (io->closing)
        return;
    io->closing = true;
    io->redraw_at = 0;
    struct io_loop *loop = io->loop;
    loop->retiring = true;
    if (io->detach)
        io->detach(io);
    for (sw_io *child = loop->scopes; child; child = child->next)
        if (child->parent == io)
            io_retire(child);
    for (struct io_op *op = loop->ops; op; op = op->next) {
        if (op->io == io) {
            op->cancelled = true;
            work_cancel(op);
            if (!op->running)
                op_detach(op);
        }
    }
}

void io_redraw(sw_io *io) {
    int64_t now = io->gap ? io_now() : 0;

    if (io->gap && !io->loop->shot && now - io->drawn_at < io->gap) {
        io->redraw_at = io->drawn_at + io->gap;
        return;
    }
    io->drawn_at = now;
    io->redraw_at = 0;
    io->loop->redraw = true;
}

bool io_busy(const sw_io *io) {
    if (io->running)
        return true;
    for (struct io_op *op = io->loop->ops; op; op = op->next)
        if (op->io == io)
            return true;
    for (sw_io *child = io->loop->scopes; child; child = child->next)
        if (child->parent == io)
            return true;
    return false;
}

/* The list is newest first, so children always finish before their parent. */
static void scope_reap(struct io_loop *loop) {
    for (struct io_op *op = loop->ops, *next; op; op = next) {
        next = op->next;
        if (op->cancelled && !op->running && !op_in_flight(op) &&
            !op->cancelling)
            op_free(loop, op);
    }
    for (sw_io **at = &loop->scopes; *at;) {
        sw_io *io = *at;
        if (io->idle && !io->closing && !io_busy(io))
            io->idle(io);
        if (io->closing && !io_busy(io)) {
            *at = io->next;
            if (loop->keep_close)
                loop->keep_close(loop, io); /* before its values go */
            scope_finish(io);
            free(io);
        } else {
            at = &io->next;
        }
    }
}

void io_loop_close(struct io_loop *loop) {
    loop->closing = true;
    for (sw_io *io = loop->scopes; io; io = io->next)
        io_retire(io);
    if (loop->keep_close)
        loop->keep_close(loop, NULL);
    /* Tell all of them to stop before waiting for the first. */
    for (struct io_op *op = loop->ops; op; op = op->next)
        work_cancel(op);
    while (loop->ops && op_cancel(loop, loop->ops)) {
    }
    scope_reap(loop);
    /* With a broken ring, closing it is all we can do. */
    while (loop->roots && !loop->ops) {
        sw_io *root = loop->roots;
        loop->roots = root->next;
        root->closing = true;
        scope_finish(root);
    }
    if (loop->open)
        io_uring_queue_exit(&loop->ring);
    if (loop->open && loop->work_join && !loop->ops)
        close(loop->work_fd);
    *loop = (struct io_loop){ 0 };
}

/* Waiting. */

static bool submit_reads(struct io_loop *loop) {
    for (struct io_op *op = loop->ops; op; op = op->next) {
        if (op->cancelled) {
            if (!op_cancel_submit(loop, op))
                return false;
            continue;
        }
        if (op->stage != OP_READ && op->stage != OP_POLL) {
            continue;
        }
        struct io_uring_sqe *sqe = get_sqe(loop);
        if (!sqe) {
            return false;
        }
        unsigned len = op->len < INT_MAX ? (unsigned)op->len : INT_MAX;
        if (op->stage == OP_READ) {
            /* Offset -1 is the file's own position, like read(). */
            if (op->write)
                io_uring_prep_write(sqe, op->fd, op->buf, len, (uint64_t)-1);
            else
                io_uring_prep_read(sqe, op->fd, op->buf, len, (uint64_t)-1);
            op->stage = OP_READING;
        } else {
            io_uring_prep_poll_add(sqe, op->fd, op->write ? POLLOUT : POLLIN);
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
    bool full = !submit_reads(loop);
    for (struct io_op *op = loop->ops; op && !loop->work_armed; op = op->next) {
        if (op->stage != OP_WORKING)
            continue;
        struct io_uring_sqe *sqe = get_sqe(loop);
        full |= !sqe;
        if (!sqe)
            break;
        io_uring_prep_poll_add(sqe, loop->work_fd, POLLIN);
        io_uring_sqe_set_data(sqe, &loop->work_fd);
        loop->work_armed = true;
    }
    /* With no room in the queue, submit what fits and come back. */
    if (full || !loop->display_armed || loop->redraw || loop->retiring) {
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
        if (op->cancelled)
            continue;
        if (op->stage == OP_DONE || op->stage == OP_DEFER) {
            wake = 0;
        } else if (op->stage == OP_TIMER || op->stage == OP_AFTER ||
                   op->settling) {
            int64_t left = op->due > now ? op->due - now : 0;
            if (wake < 0 || left < wake) {
                wake = left;
            }
        }
    }

    for (const sw_io *io = loop->scopes; io; io = io->next) {
        if (!io->redraw_at)
            continue;
        int64_t left = io->redraw_at > now ? io->redraw_at - now : 0;
        if (wake < 0 || left < wake)
            wake = left;
    }

    struct __kernel_timespec ts = {
        .tv_sec = wake / 1000,
        .tv_nsec = wake % 1000 * 1000000,
    };
    struct io_uring_cqe *cqe;
    int error = io_uring_submit_and_wait_timeout(&loop->ring, &cqe, 1,
                                                 wake < 0 ? NULL : &ts, NULL);
    reap(loop);
    for (struct io_op *op = loop->ops; op; op = op->next)
        if (op->stage == OP_WORKING && !op_in_flight(op))
            op->stage = OP_DONE;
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
    bool again, redraw;
};

static void call_run(void *arg) {
    struct call *call = arg;
    struct io_op *op = call->op;

    if (op->work && (op->work->notes || op->work->latest)) {
        op->work->tell(op->io, op->work);
        if (op->cancelled)
            return;
    }
    if (op->work && call->again)
        return;
    if (op->read_fn && op->result < 0 && op->io->fail) {
        op->io->fail(op->io, strerror(-op->result));
        return;
    }
    ptrdiff_t n =
        op->write && op->result >= 0 ? (ptrdiff_t)op->written : op->result;
    call->redraw =
        op->work      ? op->work->done(op->io, op->io->state, op->work->data)
        : op->read_fn ? op->read_fn(op->io, op->io->state, n)
                      : op->fn(op->io, op->source ? op->source : op->io->state);
}

/* again: an extra call, or notes of work that goes on; not a completion. */
static void op_run(struct io_loop *loop, struct io_op *op, bool again) {
    struct call call = { .op = op, .again = again };
    sw_io *io = op->io;
    bool run = true;
    /* A read finishes once, and a stream at its end. A failed watch reports it,
     * then stops too. */
    bool last =
        !again && ((op->read_fn && !(op->stream && op->result > 0)) ||
                   (op->changed && op->result <= 0 && op->result != -ENOBUFS));

    if (op->source) {
        if (op->fd >= 0) {
            last = op->stage == OP_DONE && op->result < 0;
            op->stage = OP_POLL;
        }
    } else if (op->work || op->stage == OP_DEFER || op->stage == OP_AFTER) {
        last = !again;
    } else if (op->stream) {
        op->stage = OP_READ; /* submitted after the callback */
    } else if (again) {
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
    op->running = op->io->running = true;
    if (run && op->io->call) {
        op->io->call(op->io->data, call_run, &call);
    } else if (run) {
        call_run(&call);
    }
    op->running = op->io->running = false;
    if (op->cancelled && op->io->closing) {
        op_detach(op); /* scope_reap frees it, once the kernel is done */
    } else if (op->cancelled) {
        /* An extra call of a device watch runs with a read in flight. */
        op_cancel(loop, op);
    } else if (last) {
        op_free(loop, op);
    }
    if (call.redraw)
        io_redraw(io);
}

/* Snapshot once per turn. An operation created in a callback waits for the
 * next one, except sw_io_every, whose first call comes before the next draw. */
enum turn { TURN_WINDOW, TURN_SHOT, TURN_SHOT_TASKS, TURN_SHOT_TIME };

/* Without a ring: run the function here, or with loop->hold up to where it
 * first tells something. True if it has returned. */
static bool work_in_place(struct io_loop *loop, struct io_op *op) {
    bool stopped = clock_go();
    if (loop->hold)
        loop->hold(loop, op->work);
    else
        op->work->run(op->work, op->work->data);
    clock_stop(stopped);
    if (!op->work->hold ||
        atomic_load_explicit(&op->work->finished, memory_order_acquire))
        return true;
    op->stage = OP_WORKING;
    return false;
}

static bool dispatch_turn(struct io_loop *loop, enum turn turn) {
    bool shot = turn != TURN_WINDOW;
    bool untimed = shot && turn != TURN_SHOT_TIME;
    int64_t now = io_now();
    loop->shot = shot;
    for (struct io_op *op = loop->ops; op; op = op->next)
        op->ticked = turn == TURN_SHOT_TASKS && !op->io->parent;

    for (struct io_op *op = loop->ops; op;) {
        bool again = false;
        if (op->cancelled || op->ticked || op->stage == OP_DEFER) {
            op = op->next;
            continue;
        }
        if ((op->stage == OP_TIMER || op->stage == OP_AFTER) &&
            (untimed || op->due <= now)) {
            /* Preserve the timer's phase but never deliver a catch-up burst. */
            op->due += op->ms;
            if (untimed || op->due <= now)
                op->due = now + op->ms;
        } else if (shot && op->stage == OP_WORK) {
            again = !work_in_place(loop, op);
        } else if (shot && op->work && op->stage == OP_DONE) {
            /* it was held, and has returned */
        } else if (op->stage == OP_WORKING &&
                   (op->work->notes || op->work->latest)) {
            again = true;
        } else if (shot || op->stage != OP_DONE) {
            if (shot || !op->settling || op->due > now) {
                op = op->next;
                continue;
            }
            again = true;
        }
        op->ticked = true;
        op_run(loop, op, again);
        op = loop->ops; /* callbacks may have cancelled other operations */
    }

    /* Deferred work runs after ready events, in registration order. A
     * continuation goes to the tail, behind any work left for next time.
     * Shots take one deterministic pass regardless of elapsed time. */
    int64_t until = 0;
    for (struct io_op *op = loop->ops; op;) {
        if (op->stage != OP_DEFER || op->cancelled || op->ticked) {
            op = op->next;
            continue;
        }
        if (!shot) {
            if (until && io_now() >= until)
                break;
            if (!until)
                until = io_now() + 2;
        }
        op->ticked = true;
        op_run(loop, op, false);
        op = loop->ops;
    }
    loop->retiring = false;
    scope_reap(loop);
    now = io_now();
    for (sw_io *io = loop->scopes; io; io = io->next)
        if (io->redraw_at && io->redraw_at <= now)
            io_redraw(io);
    bool redraw = loop->redraw;
    loop->redraw = false;
    return redraw;
}

bool io_dispatch(struct io_loop *loop) {
    return dispatch_turn(loop, TURN_WINDOW);
}

bool io_tick(struct io_loop *loop) {
    return dispatch_turn(loop, TURN_SHOT);
}

bool io_tick_tasks(struct io_loop *loop) {
    return dispatch_turn(loop, TURN_SHOT_TASKS);
}

bool io_tick_time(struct io_loop *loop) {
    return dispatch_turn(loop, TURN_SHOT_TIME);
}

int64_t io_next(const struct io_loop *loop, int64_t end) {
    int64_t soon = io_now() + 1;

    for (const struct io_op *op = loop->ops; op; op = op->next) {
        int64_t at = end;
        if (op->cancelled)
            continue;
        if (op->stage == OP_TIMER || op->stage == OP_AFTER)
            at = op->due;
        else if (op->stage == OP_DEFER || op->stage == OP_WORK)
            at = soon;
        if (at < end)
            end = at < soon ? soon : at;
    }
    return end;
}

bool io_holds(const struct io_loop *loop) {
    for (const struct io_op *op = loop->ops; op; op = op->next)
        if (op->stage == OP_WORKING && op->work->hold && !op->cancelled)
            return true;
    return false;
}

void io_finish_held(struct io_loop *loop) {
    bool stopped = clock_go();
    for (struct io_op *op = loop->ops; op; op = op->next) {
        if (op->stage == OP_WORKING && op->work->hold && !op->cancelled) {
            op->work->hold->let_go(op->work);
            loop->work_join(op->work);
            op->stage = OP_DONE;
        }
    }
    clock_stop(stopped);
}

/* The public calls. */

int sw_io_defer(sw_io *io, bool (*fn)(sw_io *, void *)) {
    struct io_op *op = op_new(io, OP_DEFER, 0);
    if (!op)
        return 0;
    op->fn = fn;
    return op->id;
}

int sw_io_after(sw_io *io, int ms, bool (*fn)(sw_io *, void *)) {
    if (ms < 0)
        return 0;
    if (!ms)
        return sw_io_defer(io, fn);
    struct io_op *op = op_new(io, OP_AFTER, 0);
    if (!op)
        return 0;
    op->due = io_now() + ms;
    op->fn = fn;
    return op->id;
}

int io_source(sw_io *io, void *data, int fd, int ms,
              bool (*fn)(sw_io *, void *), void (*release)(void *)) {
    struct io_op *op = op_new(io, fd >= 0 ? OP_POLL : OP_TIMER, 0);
    if (!op)
        return 0;
    op->fd = fd;
    op->ms = ms;
    op->source = data;
    op->release = release;
    op->fn = fn;
    return op->id;
}

int io_work(sw_io *io, sw_thread *work) {
    struct io_op *op = op_new(io, io->loop->open ? OP_WORKING : OP_WORK, 0);
    if (!op)
        return 0;
    op->work = work;
    return op->id;
}

static struct io_op *op_find(sw_io *io, int id) {
    for (struct io_op *op = io->loop->ops; op; op = op->next)
        if (op->id == id && op->io == io)
            return op;
    return NULL;
}

bool io_active(sw_io *io, int id) {
    struct io_op *op = op_find(io, id);
    return op && !op->cancelled;
}

/* A listener can ask for a call next turn without its descriptor: for a
 * backlog, or for what arrived before it was registered. */
void io_again(sw_io *io, int id) {
    struct io_op *op = op_find(io, id);
    if (!op || op_in_flight(op) || op->cancelled || !op->source)
        return;
    if (op->fd < 0) {
        op->due = 0; /* a timer: now, then on from there */
    } else {
        op_unlink(io->loop, op);
        op->stage = OP_DEFER;
        op_push(io->loop, op);
    }
}

int sw_io_every(sw_io *io, int ms, bool (*fn)(sw_io *io, void *state)) {
    struct io_op *op = op_new(io, OP_TIMER, 0);

    if (!op) {
        return 0;
    }
    op->ms = ms > 0 ? ms : 1;
    op->ticked = false;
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
    op->len = len;
    op->read_fn = fn;
    return op->id;
}

int sw_io_stream(sw_io *io, int fd, void *buf, size_t len,
                 bool (*fn)(sw_io *io, void *state, ptrdiff_t n)) {
    int id = sw_io_read(io, fd, buf, len, fn);

    if (id)
        op_find(io, id)->stream = true;
    return id;
}

static void broken_pipe(int signal) {
    (void)signal;
}

/* Writing to a pipe or socket that the other end has closed raises SIGPIPE,
 * which ends the program. The kernel writes when there is room, which can be at
 * any time, so blocking the signal around our own calls isn't enough. With a
 * handler the write only fails, and unlike SIG_IGN, programs that the app
 * starts don't inherit it. A choice of the app's own stays. */
static void survive_broken_pipes(void) {
    struct sigaction now;

    if (sigaction(SIGPIPE, NULL, &now) == 0 && !(now.sa_flags & SA_SIGINFO) &&
        now.sa_handler == SIG_DFL) {
        struct sigaction ours = { .sa_handler = broken_pipe,
                                  .sa_flags = SA_RESTART };
        sigemptyset(&ours.sa_mask);
        sigaction(SIGPIPE, &ours, NULL);
    }
}

int sw_io_write(sw_io *io, int fd, const void *buf, size_t len,
                bool (*fn)(sw_io *io, void *state, ptrdiff_t n)) {
    int id = sw_io_read(io, fd, (void *)buf, len, fn); /* never written to */

    if (id) {
        op_find(io, id)->write = true;
        survive_broken_pipes();
    }
    return id;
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
    struct io_op *op = op_find(io, id);
    if (op)
        op_cancel(io->loop, op);
}

#ifdef SWAN_BACKDROP
sw_io *sw_io_open(sw_io *parent, void *state,
                  void (*call)(void *data, void (*run)(void *arg), void *arg),
                  void *data) {
    sw_io *io = io_child(parent, state);
    if (io) {
        io->call = call;
        io->data = data;
    }
    return io;
}

void sw_io_close(sw_io *io) {
    struct io_loop *loop = io->loop;
    io_retire(io);
    /* The host may unload this module as soon as we return. Drain only
     * this subtree, leaving unrelated scopes asynchronous. */
    for (struct io_op *op = loop->ops, *next; op; op = next) {
        next = op->next;
        for (sw_io *owner = op->io; owner; owner = owner->parent) {
            if (owner == io) {
                op_cancel(loop, op);
                break;
            }
        }
    }
    scope_reap(loop);
}
#endif
