/* sw_io_thread: a function on a thread of its own, for what needs the CPU for
 * too long. Not a pool: what mostly waits belongs in the ring, and the app
 * knows best how many of these to have at once. */
#define _GNU_SOURCE
#include "io.h"
#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/eventfd.h>

/* For what the loop only calls through a pointer. In swan-all.c GCC guesses
 * which function that is, and calls it directly, so every app would link it. */
#if defined(__GNUC__) && !defined(__clang__)
#define WORK_OPTIONAL __attribute__((noipa))
#else
#define WORK_OPTIONAL
#endif

static void work_wake(sw_thread *w) {
    while (eventfd_write(w->wake, 1) < 0 && errno == EINTR) {
    }
}

static void *work_thread(void *data) {
    sw_thread *w = data;

    w->run(w, w->data);
    atomic_store_explicit(&w->finished, true, memory_order_release);
    /* w and the eventfd stay until this thread has been joined. */
    work_wake(w);
    return NULL;
}

/* Waits for the function, if it hasn't returned. */
WORK_OPTIONAL static void work_join(sw_thread *w) {
    if (w->started)
        pthread_join(w->thread, NULL);
    w->started = false;
}

bool sw_thread_cancelled(const sw_thread *work) {
    return atomic_load_explicit(&work->cancelled, memory_order_relaxed);
}

static void work_misuse(const char *text) {
    fprintf(stderr, "swan: sw_thread_notify: %s\n", text);
    abort();
}

void sw_thread_notify_bytes(sw_thread *w, const void *event, size_t size) {
    if (!w->notifies)
        work_misuse("this work isn't part of a task; start it with the io from "
                    "sw_task_run");
    if (sw_thread_cancelled(w))
        return;
    struct work_note *note =
        size <= SIZE_MAX - sizeof *note ? malloc(sizeof *note + size) : NULL;
    if (!note)
        work_misuse("out of memory");
    memcpy(note->event, event, size);
    struct work_note *before =
        atomic_load_explicit(&w->notes, memory_order_relaxed);
    do
        note->next = before;
    while (!atomic_compare_exchange_weak_explicit(
        &w->notes, &before, note, memory_order_release, memory_order_relaxed));
    /* From here the loop can free note. If others were waiting, it has been
     * woken for those and takes them all at once. */
    if (!before && w->wake >= 0)
        work_wake(w);
    if (w->hold)
        w->hold->park(w);
}

void work_show(sw_thread *w, const void *event, size_t size) {
    if (sw_thread_cancelled(w))
        return;
    struct work_note *note =
        size <= SIZE_MAX - sizeof *note ? malloc(sizeof *note + size) : NULL;
    if (!note)
        work_misuse("out of memory");
    memcpy(note->event, event, size);
    /* The one before, if the loop hasn't taken it: it has been woken for it. */
    struct work_note *before =
        atomic_exchange_explicit(&w->latest, note, memory_order_acq_rel);
    free(before);
    if (!before && w->wake >= 0)
        work_wake(w);
    if (w->hold)
        w->hold->park(w);
}

/* On the loop's thread, from a callback of io. */
WORK_OPTIONAL static void work_tell(sw_io *io, sw_thread *w) {
    struct work_note *note =
        atomic_exchange_explicit(&w->notes, NULL, memory_order_acquire);
    struct work_note *first = NULL;

    while (note) {
        struct work_note *next = note->next;
        note->next = first;
        first = note;
        note = next;
    }
    while (first) {
        struct work_note *next = first->next;
        io->notify(io, first->event); /* does nothing once io has ended */
        free(first);
        first = next;
    }
    note = atomic_exchange_explicit(&w->latest, NULL, memory_order_acquire);
    if (note)
        io->notify(io, note->event);
    free(note);
}

int sw_io_thread(sw_io *io, void (*run)(sw_thread *work, void *data),
                 void *data, bool (*done)(sw_io *io, void *state, void *data)) {
    struct io_loop *loop = io->loop;

    if (loop->open && !loop->work_join) {
        loop->work_fd = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
        if (loop->work_fd < 0)
            return 0;
        loop->work_join = work_join;
    }
    sw_thread *w = calloc(1, sizeof *w);
    if (!w)
        return 0;
    w->run = run;
    w->data = data;
    w->done = done;
    w->wake = loop->open ? loop->work_fd : -1;
    w->notifies = io->notify;
    w->tell = work_tell;
    atomic_init(&w->notes, NULL);
    atomic_init(&w->latest, NULL);
    atomic_init(&w->cancelled, false);
    atomic_init(&w->finished, false);
    int id = io_work(io, w);
    if (!id) {
        free(w);
        return 0;
    }
    if (!loop->open)
        return id; /* a shot: the loop calls run itself */

    /* Signals are for the app's own thread. */
    sigset_t all, old;
    sigfillset(&all);
    pthread_sigmask(SIG_SETMASK, &all, &old);
    w->started = pthread_create(&w->thread, NULL, work_thread, w) == 0;
    pthread_sigmask(SIG_SETMASK, &old, NULL);
    if (!w->started) {
        atomic_store(&w->finished, true);
        sw_io_cancel(io, id);
        return 0;
    }
    return id;
}
