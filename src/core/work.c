/* sw_io_work: a function on a thread of its own, for what needs the CPU for
 * too long. Not a pool: what mostly waits belongs in the ring, and the app
 * knows best how many of these to have at once. */
#define _GNU_SOURCE
#include "io.h"
#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <stdlib.h>
#include <sys/eventfd.h>

/* For what the loop only calls through a pointer. In swan.c GCC guesses which
 * function that is, and calls it directly, so every app would link it. */
#if defined(__GNUC__) && !defined(__clang__)
#define WORK_OPTIONAL __attribute__((noipa))
#else
#define WORK_OPTIONAL
#endif

static void *work_thread(void *data) {
    sw_work *w = data;

    w->run(w, w->data);
    atomic_store_explicit(&w->finished, true, memory_order_release);
    /* w and the eventfd stay until this thread has been joined. */
    while (eventfd_write(w->wake, 1) < 0 && errno == EINTR) {
    }
    return NULL;
}

/* Waits for the function, if it hasn't returned. */
WORK_OPTIONAL static void work_join(sw_work *w) {
    if (w->started)
        pthread_join(w->thread, NULL);
    w->started = false;
}

bool sw_work_cancelled(const sw_work *work) {
    return atomic_load_explicit(&work->cancelled, memory_order_relaxed);
}

int sw_io_work(sw_io *io, void (*run)(sw_work *work, void *data), void *data,
               bool (*done)(sw_io *io, void *state, void *data)) {
    struct io_loop *loop = io->loop;

    if (loop->open && !loop->work_join) {
        loop->work_fd = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
        if (loop->work_fd < 0)
            return 0;
        loop->work_join = work_join;
    }
    sw_work *w = calloc(1, sizeof *w);
    if (!w)
        return 0;
    w->run = run;
    w->data = data;
    w->done = done;
    w->wake = loop->work_fd;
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
