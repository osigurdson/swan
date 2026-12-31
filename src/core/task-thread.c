/* A task that is one function on a thread. The thread has a copy of the state,
 * and what draw sees only changes here, on the loop's thread. */
#define _GNU_SOURCE
#include "io.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void thread_misuse(const char *call, const char *text) {
    fprintf(stderr, "swan: %s: %s\n", call, text);
    abort();
}

static void thread_run(sw_thread *w, void *data) {
    struct task_thread *t = data;
    t->fn(w, t->copy);
}

static struct task_thread *thread_of(sw_thread *w, const char *call) {
    if (w->run != thread_run)
        thread_misuse(call, "only for the function of sw_task_run_thread");
    return w->data;
}

static void thread_shown(void *state, const void *event) {
    memcpy(state, event, task_thread_of(state)->size);
}

static bool thread_done(sw_io *io, void *state, void *data) {
    struct task_thread *t = data;

    memcpy(state, t->copy, t->size);
    if (t->error)
        sw_task_fail(io, t->error);
    else
        sw_task_done(io);
    return true;
}

static bool thread_begin(sw_io *io, void *state) {
    struct task_thread *t = task_thread_of(state);

    t->copy = malloc(t->size);
    if (!t->copy) {
        sw_task_fail(io, "Out of memory");
        return true;
    }
    memcpy(t->copy, state, t->size);
    sw_task_on_notify(io, thread_shown);
    if (!sw_io_thread(io, thread_run, t, thread_done))
        sw_task_fail(io, "Couldn't start a thread");
    return true;
}

void sw_task_run_thread(sw_task *task, void (*fn)(sw_thread *work, void *state),
                        const void *init) {
    if (!fn)
        thread_misuse("sw_task_run_thread", "fn is NULL; pass the function to "
                                            "run on the thread");
    task_run_with(task, thread_begin, init, fn);
}

void sw_thread_show(sw_thread *work) {
    const struct task_thread *t = thread_of(work, "sw_thread_show");
    work_show(work, t->copy, t->size);
}

void sw_thread_fail(sw_thread *work, const char *message) {
    struct task_thread *t = thread_of(work, "sw_thread_fail");

    if (!message)
        thread_misuse("sw_thread_fail", "message is NULL; say what went wrong");
    if (t->error)
        return;
    t->error = strdup(message);
    if (!t->error)
        thread_misuse("sw_thread_fail", "out of memory");
}
