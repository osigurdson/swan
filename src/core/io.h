/* Internal: event sources (timers, reads, watched files) on one io_uring.
 *
 * The loop waits on the ring for everything, the Wayland socket included.
 * Each sw_io is a scope with its own state pointer: one for the app,
 * one for the window, and one per module when swan run --watch reloads code. */
#ifndef SWAN_IO_H
#define SWAN_IO_H

#include "liburing.h"
#include "swan.h"
#include <pthread.h>
#include <semaphore.h>
#include <stdatomic.h>
#include <stddef.h>

struct io_loop;
struct io_op;
struct keep;

/* What a sw_thread_notify sent, until the loop passes it on. */
struct work_note {
    struct work_note *next;
    _Alignas(max_align_t) unsigned char event[];
};

/* The function pointers here that lead to optional parts are volatile, so the
 * compiler stores and calls them as written. GCC 16 otherwise stores two at
 * once, from one table with such pairs from all of swan-all.c, so an app that
 * uses any of those parts links them all. make check looks for that. */

/* For swan agent, which can hold a function where it first tells something
 * (shot.c). Function pointers, so apps don't link it. */
struct work_hold {
    void (*volatile park)(sw_thread *work);   /* on its thread */
    void (*volatile let_go)(sw_thread *work); /* it won't be held again */
    sem_t stopped, go;
    bool parked;
};

/* One call of sw_io_thread, with a thread of its own (work.c). */
struct sw_thread {
    void (*run)(sw_thread *work, void *data);
    void *data;
    bool (*done)(sw_io *io, void *state, void *data);
    pthread_t thread;
    int wake; /* the loop's work_fd */
    bool started;
    bool notifies; /* in a task, so there is someone to notify */
    _Atomic bool cancelled, finished;
    /* Newest first. The thread adds one, the loop takes them all. */
    struct work_note *_Atomic notes;
    /* From sw_thread_show: a newer one replaces it. */
    struct work_note *_Atomic latest;
    void (*tell)(sw_io *io, sw_thread *work); /* pass them on */
    struct work_hold *hold;                   /* or NULL */
};

/* What sw_task_run_thread (work.c) keeps in a run of a task (task.c). */
struct task_thread {
    void (*fn)(sw_thread *work, void *state);
    size_t size;
    void *copy;  /* of the state, for the thread */
    char *error; /* from sw_thread_fail */
};
/* sw_task_run, with the function of the thread that fn will start. */
void task_run_with(sw_task *task, bool (*fn)(sw_io *io, void *state),
                   const void *init,
                   void (*thread)(sw_thread *work, void *state));
struct task_thread *task_thread_of(void *state);
/* sw_thread_notify, but only the last one is kept (work.c). */
void work_show(sw_thread *w, const void *event, size_t size);

struct sw_io {
    struct io_loop *loop;
    void *state; /* passed to every callback */
    /* Optional: runs run(arg) somewhere else, such as another thread. */
    void (*call)(void *data, void (*run)(void *arg), void *arg);
    void *data;
    sw_io *next, *parent;
    struct io_cleanup *cleanups;
    bool closing, running;
    /* Task hooks. detach severs contact with the UI immediately. release
     * frees private state after the scope's last callback and kernel use. */
    void *task;
    void (*volatile detach)(sw_io *io);
    void (*volatile release)(sw_io *io);
    void (*volatile notify)(sw_io *io, const void *event);
    void (*volatile idle)(sw_io *io); /* it has nothing left to wait for */
    void (*volatile fail)(sw_io *io, const char *message);
    /* For .max_fps of a task: at least gap ms between the frames that this
     * scope asks for. redraw_at is when to ask, if one is held back, or 0. */
    int gap;
    int64_t drawn_at, redraw_at;
};

/* Zero-initialize. Timers work without a ring, which is how screenshots run
 * where io_uring is blocked. Reads only start once the ring is open. */
struct io_loop {
    struct io_uring ring;
    bool open;
    struct io_op *ops;
    sw_io *scopes; /* children before parents */
    sw_io *roots;  /* caller-owned scopes with cleanups */
    bool redraw, retiring, closing;
    bool shot; /* dispatching for a screenshot, where no time passes */
    int last_id;
    bool display_armed, display_ready;

    /* Once an app has used sw_io_thread. A function pointer, so others don't
     * link it. Threads write to the eventfd when they are done or have
     * something to tell. */
    void (*volatile work_join)(sw_thread *work);
    int work_fd;
    bool work_armed;
    /* In a shot: start one, and return when it has told something or is done.
     * NULL to run it all at once. */
    void (*volatile hold)(struct io_loop *loop, sw_thread *work);

    /* Settings (keep.c). Function pointers, so apps that keep none don't
     * link it. */
    struct keep *keeps;
    int64_t keep_at; /* when to save them, or 0 */
    void (*volatile keep_check)(struct io_loop *loop);
    /* Save, then forget those of io, or all if it is NULL. */
    void (*volatile keep_close)(struct io_loop *loop, const sw_io *io);
};

/* Borrow the parent's dispatch context. Retirement is immediate for callbacks
 * and deferred for resources. Closing the loop or hot module drains both. */
sw_io *io_child(sw_io *parent, void *state);
void io_retire(sw_io *io);
/* Ask for a frame, now or when its gap is over. */
void io_redraw(sw_io *io);
/* Something of it is pending or running, or a scope inside it is there. */
bool io_busy(const sw_io *io);

/* Recurring private source. On success owns fd (POLLIN, if nonnegative)
 * or schedules a timer every ms. release(data) detaches the listener. */
int io_source(sw_io *io, void *data, int fd, int ms,
              bool (*fn)(sw_io *, void *), void (*release)(void *));
void io_again(sw_io *io, int id);
/* Follow work, and free it in the end. The caller starts its thread, or
 * without a ring the next turn runs it. An id, or 0 on failure. */
int io_work(sw_io *io, sw_thread *work);
bool io_active(sw_io *io, int id);

int64_t io_now(void); /* monotonic ms */
/* For screenshots: it is ms, until the next call. 0 lets it go on. */
void io_stop_clock(int64_t ms);

/* 0, or a negative errno. */
int io_loop_open(struct io_loop *loop);
/* Saves settings and cancels everything. No buffer passed to sw_io_read or
 * sw_io_write is used afterwards. */
void io_loop_close(struct io_loop *loop);

/* Submit reads and writes, then wait until something is ready or wake ms pass
 * (-1 for no limit). *display is set when display_fd has input. 0 or a negative
 * errno. */
int io_wait(struct io_loop *loop, int display_fd, int64_t wake, bool *display);
/* Run the callbacks that are due. True if any of them asked for a redraw. */
bool io_dispatch(struct io_loop *loop);
/* For screenshots: run each timer once, whether or not it's due. */
bool io_tick(struct io_loop *loop);
/* The same for the scopes that began while drawing, leaving the app's timers.
 */
bool io_tick_tasks(struct io_loop *loop);
/* As the window does: only the timers that are due. */
bool io_tick_time(struct io_loop *loop);
/* When something is due, if that is before end. What is deferred is due in a
 * ms, as time only passes between turns. */
int64_t io_next(const struct io_loop *loop, int64_t end);
/* Let what loop->hold holds return. The next turn calls done. */
void io_finish_held(struct io_loop *loop);

#endif
