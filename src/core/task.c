/* Tasks: one run of work at a time for a component, with its status.
 *
 * The handle is a sw_state of its own, and lives as long as the component.
 * Each run has an I/O scope and memory of its own. Both the handle and the
 * scope use that memory: draw shows what is in it, also when the run is over,
 * and the kernel may still write to it when the component has gone. So it is
 * freed when both have let go. Otherwise the two only know each other through
 * run->task and task->io, and task_detach cuts both at once. */
#define _GNU_SOURCE
#include "io.h"
#include "ui.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* For what is only called through pointers. In swan-all.c GCC guesses which
 * function that is, and calls it directly, so every app would link it. */
#if defined(__GNUC__) && !defined(__clang__)
#define TASK_OPTIONAL __attribute__((noipa))
#else
#define TASK_OPTIONAL
#endif

struct ui_task {
    sw_task shown; /* first: the pointer that apps have */
    sw_ui *ui;
    struct ui_task *next;
    sw_io *parent; /* for new runs: the app's scope, or the hot module's */
    sw_io *io;     /* the current run, or NULL */
    size_t size;   /* of the state */
    int gap;       /* for .max_fps: ms between frames, or 0 */
    /* Newest first: the one in shown.state, then those that this frame's draw
     * may still have a pointer to. */
    struct task_run *runs;
    char *message; /* shown.error, unless copying it failed */
};

struct task_run {
    struct ui_task *task; /* NULL once it is over */
    struct task_run *next;
    sw_notify_fn notify;
    struct task_thread thread;
    bool used;         /* it has run, so its state isn't zeroed any more */
    bool held, scoped; /* by the handle, and by an I/O scope */
    _Alignas(max_align_t) unsigned char state[];
};

static void task_misuse(const char *call, const char *text) {
    fprintf(stderr, "swan: %s: %s\n", call, text);
    abort();
}

static struct task_run *run_of(sw_io *io, const char *call) {
    if (!io || !io->task)
        task_misuse(call, "this isn't the io of a task; pass the one from "
                          "sw_task_run");
    return io->task;
}

static void run_free(struct task_run *run) {
    if (!run->held && !run->scoped)
        free(run);
}

static void new_state(struct ui_task *t, const char *call) {
    struct task_run *run = t->size <= SIZE_MAX - sizeof *run
                               ? calloc(1, sizeof *run + t->size)
                               : NULL;
    if (!run)
        task_misuse(call, "out of memory");
    run->held = true;
    run->next = t->runs;
    t->runs = run;
    t->shown.state = run->state;
}

/* All of them from *at on. */
static void let_go(struct task_run **at) {
    while (*at) {
        struct task_run *run = *at;
        *at = run->next;
        run->held = false;
        run_free(run);
    }
}

static void clear_error(struct ui_task *t) {
    free(t->message);
    t->message = NULL;
    t->shown.error = NULL;
}

/* From io_retire, whoever called it: the app, a reload or the end of sw_run. */
TASK_OPTIONAL static void task_detach(sw_io *io) {
    struct task_run *run = io->task;
    struct ui_task *t = run->task;

    run->task = NULL;
    t->io = NULL;
    if (t->shown.status == SW_TASK_RUNNING)
        t->shown.status = SW_TASK_CANCELLED;
    io->loop->redraw = true;
}

TASK_OPTIONAL static void task_release(sw_io *io) {
    struct task_run *run = io->task;

    free(run->thread.copy);
    free(run->thread.error);
    run->thread = (struct task_thread){ 0 };
    run->scoped = false;
    run_free(run);
}

/* The state at bytes is about to be freed: a handle's, or another. */
TASK_OPTIONAL static void forget_task(sw_ui *ui, void *bytes) {
    for (struct ui_task **at = &ui->tasks; *at;) {
        struct ui_task *t = *at;
        if ((void *)t == bytes) {
            if (t->io)
                io_retire(t->io);
            clear_error(t);
            let_go(&t->runs);
            *at = t->next;
        } else {
            at = &t->next;
        }
    }
}

sw_task *sw_task_at(sw_ui *ui, const char *site, const char *type, size_t size,
                    const sw_task_options *options) {
    struct ui_task *t = sw_state_bytes(ui, site, type, sizeof *t);

    if (!t->ui) {
        t->ui = ui;
        t->next = ui->tasks;
        ui->tasks = t;
        ui->forget_task = forget_task;
        t->size = size;
        new_state(t, "sw_task");
    }
    /* A new frame, so draw has no older pointers. */
    let_go(&t->runs->next);
    t->parent = ui->app_io;
    if (options->max_fps < 0)
        task_misuse("sw_task", "max_fps can't be negative; leave it 0 for no "
                               "limit of its own");
    t->gap = options->max_fps ? (999 + options->max_fps) / options->max_fps : 0;
    if (t->io) {
        t->io->gap = t->gap;
        t->io->drawn_at = t->gap ? io_now() : 0; /* this frame shows it all */
        t->io->redraw_at = 0;
    }
    return &t->shown;
}

/* Nothing would ever call it again. Usually a callback forgot to end the run,
 * but starting something can also fail. */
TASK_OPTIONAL static void task_idle(sw_io *io) {
    fprintf(stderr, "swan: sw_task_run: a task has nothing left to wait for, "
                    "but sw_task_done or sw_task_fail wasn't called\n");
    sw_task_fail(io, "Stopped before it was done");
}

struct task_thread *task_thread_of(void *state) {
    char *run = (char *)state - offsetof(struct task_run, state);
    return &((struct task_run *)(void *)run)->thread;
}

void sw_task_run(sw_task *task, bool (*fn)(sw_io *io, void *state),
                 const void *init) {
    task_run_with(task, fn, init, NULL);
}

void task_run_with(sw_task *task, bool (*fn)(sw_io *io, void *state),
                   const void *init,
                   void (*thread)(sw_thread *work, void *state)) {
    struct ui_task *t = (struct ui_task *)task;

    if (!t)
        task_misuse("sw_task_run", "task is NULL; pass the one from sw_task");
    if (!fn)
        task_misuse("sw_task_run", "fn is NULL; pass the function that starts "
                                   "the work");
    if (!t->parent)
        task_misuse("sw_task_run", "this window has no event loop");
    if (t->io)
        io_retire(t->io);
    clear_error(t);

    if (t->runs->used)
        new_state(t, "sw_task_run");
    struct task_run *run = t->runs;
    sw_io *io = io_child(t->parent, run->state);
    if (!io)
        task_misuse("sw_task_run", "out of memory");
    if (init)
        memmove(run->state, init, t->size); /* could be this very state */
    run->thread = (struct task_thread){ .fn = thread, .size = t->size };
    run->task = t;
    run->used = run->scoped = true;
    io->task = run;
    io->detach = task_detach;
    io->release = task_release;
    io->notify = sw_task_notify;
    io->idle = task_idle;
    io->fail = sw_task_fail;
    io->gap = t->gap;
    io->drawn_at = t->gap ? io_now() : 0;
    t->io = io;
    t->shown.status = SW_TASK_RUNNING;
    io->loop->redraw = true;

    /* fn may end the run or start another. This one's memory stays until the
     * loop's next turn. */
    io->running = true;
    fn(io, run->state); /* it is drawn again in any case */
    io->running = false;
    if (run->task && !io_busy(io))
        task_idle(io);
}

void sw_task_on_notify(sw_io *io, sw_notify_fn notify) {
    run_of(io, "sw_task_on_notify")->notify = notify;
}

void sw_task_cancel(sw_task *task) {
    struct ui_task *t = (struct ui_task *)task;

    if (t->io)
        io_retire(t->io);
}

void sw_task_reset(sw_task *task) {
    struct ui_task *t = (struct ui_task *)task;

    if (t->shown.status == SW_TASK_IDLE)
        return;
    sw_task_cancel(task);
    clear_error(t);
    new_state(t, "sw_task_reset");
    t->shown.status = SW_TASK_IDLE;
    t->parent->loop->redraw = true;
}

void sw_task_notify(sw_io *io, const void *event) {
    struct task_run *run = run_of(io, "sw_task_notify");

    if (!io->running)
        task_misuse("sw_task_notify",
                    "only a callback of this io can call it; use sw_io_defer "
                    "to have one called soon");
    if (!run->task)
        return;
    if (!run->notify)
        task_misuse("sw_task_notify", "nobody to tell; call sw_task_on_notify "
                                      "first");
    io_redraw(io);
    /* This may cancel the run or start another. io_dispatch keeps the memory
     * of this one until the callback that called us has returned. */
    run->notify(sw_io_state(io), event);
}

void sw_task_done(sw_io *io) {
    struct task_run *run = run_of(io, "sw_task_done");

    if (run->task) {
        run->task->shown.status = SW_TASK_DONE;
        io_retire(io);
    }
}

void sw_task_fail(sw_io *io, const char *message) {
    struct task_run *run = run_of(io, "sw_task_fail");
    struct ui_task *t = run->task;

    if (!message)
        task_misuse("sw_task_fail", "message is NULL; say what went wrong");
    if (t) {
        t->message = strdup(message);
        t->shown.error = t->message ? t->message : "out of memory";
        t->shown.status = SW_TASK_ERROR;
        io_retire(io);
    }
}
