/* Tasks: one run of work at a time for a component, with its status.
 *
 * The handle is a sw_state of its own, and lives as long as the component.
 * Each run has an I/O scope and memory of its own, which the kernel may still
 * use after the component has gone. The two only know each other through
 * run->task and task->io, and task_detach cuts both at once. */
#define _GNU_SOURCE
#include "io.h"
#include "ui.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* For what is only called through pointers. In swan.c GCC guesses which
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
    sw_io *parent;  /* for new runs: the app's scope, or the hot module's */
    sw_io *io;      /* the current run, or NULL */
    void *receiver; /* the run's data, if that is a sw_state */
    char *message;  /* shown.error, unless copying it failed */
};

struct task_run {
    struct ui_task *task; /* NULL once it is over */
    sw_notify_fn notify;
    void *data;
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
    t->receiver = NULL;
    if (t->shown.status == SW_TASK_RUNNING)
        t->shown.status = SW_TASK_CANCELLED;
    io->loop->redraw = true;
}

TASK_OPTIONAL static void task_release(sw_io *io) {
    free(io->task);
}

/* The state at bytes is about to be freed: a handle's, a receiver's, or
 * neither. */
TASK_OPTIONAL static void forget_task(sw_ui *ui, void *bytes) {
    for (struct ui_task **at = &ui->tasks; *at;) {
        struct ui_task *t = *at;
        bool gone = (void *)t == bytes;
        if (t->io && (gone || t->receiver == bytes))
            io_retire(t->io);
        if (gone) {
            clear_error(t);
            *at = t->next;
        } else {
            at = &t->next;
        }
    }
}

sw_task *sw_task_at(sw_ui *ui, const char *site) {
    struct ui_task *t = sw_state_bytes(ui, site, "sw_task", sizeof *t);

    if (!t->ui) {
        t->ui = ui;
        t->next = ui->tasks;
        ui->tasks = t;
        ui->forget_task = forget_task;
    }
    t->parent = ui->app_io;
    return &t->shown;
}

/* Nothing would ever call it again. Usually a callback forgot to end the run,
 * but starting something can also fail. */
TASK_OPTIONAL static void task_idle(sw_io *io) {
    fprintf(stderr, "swan: sw_task_run: a task has nothing left to wait for, "
                    "but sw_task_done or sw_task_fail wasn't called\n");
    sw_task_fail(io, "Stopped before it was done");
}

void sw_task_run_bytes(sw_task *task, size_t size, sw_task_fn fn, void *data) {
    struct ui_task *t = (struct ui_task *)task;

    if (!t)
        task_misuse("sw_task_run", "task is NULL; pass the one from sw_task");
    if (!fn)
        task_misuse("sw_task_run", "fn is NULL; pass the function that starts "
                                   "the work");
    if (!t->parent)
        task_misuse("sw_task_run", "this window has no event loop");
    bool kept = data && ui_owns_state(t->ui, data);
    if (data && !kept && data != t->parent->state)
        task_misuse("sw_task_run", "data can be NULL, the app's state or a "
                                   "pointer from sw_state, so that Swan "
                                   "knows when it goes away");
    if (t->io)
        io_retire(t->io);
    clear_error(t);

    struct task_run *run =
        size <= SIZE_MAX - sizeof *run ? calloc(1, sizeof *run + size) : NULL;
    sw_io *io = run ? io_child(t->parent, run->state) : NULL;
    if (!io)
        task_misuse("sw_task_run", "out of memory");
    run->task = t;
    run->data = data;
    io->task = run;
    io->detach = task_detach;
    io->release = task_release;
    io->notify = sw_task_notify;
    io->idle = task_idle;
    t->io = io;
    t->receiver = kept ? data : NULL;
    t->shown.status = SW_TASK_RUNNING;
    io->loop->redraw = true;

    /* fn may end the run or start another. This one's memory stays until the
     * loop's next turn. */
    io->running = true;
    fn(io, run->state, data);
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
    io->loop->redraw = true;
    /* This may cancel the run or start another. io_dispatch keeps the memory
     * of this one until the callback that called us has returned. */
    run->notify(run->data, event);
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
