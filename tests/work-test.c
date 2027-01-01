/* sw_io_thread: that functions run elsewhere and are heard of here, and that
 * nothing they use goes away before they return. */
#define _GNU_SOURCE
#include "io.h"
#include "swan-host.h"
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

enum { PARTS = 100 };

struct state;
struct part {
    struct state *all;
    int from, sum;
    pthread_t thread;
};
struct state {
    struct part parts[PARTS];
    int done, ticks;
    pthread_t thread;
};

static struct io_loop loop;
static int display[2];
/* For functions that wait until the test lets them go on. */
static _Atomic int running, returned;
static _Atomic bool go;
static int called, released, cleaned;

static bool turn(int ms) {
    bool ready;

    assert(io_wait(&loop, display[0], ms, &ready) == 0);
    return io_dispatch(&loop);
}

static void until(_Atomic int *count, int want) {
    int64_t end = io_now() + 5000;

    while (atomic_load(count) < want && io_now() < end)
        usleep(200);
    assert(atomic_load(count) >= want);
}

static void clear(void) {
    running = returned = 0;
    go = false;
    called = released = cleaned = 0;
}

static void sum(sw_thread *work, void *data) {
    struct part *p = data;

    (void)work;
    p->thread = pthread_self();
    p->sum = 0;
    for (int i = 0; i < 1000; i++)
        p->sum += p->from + i;
}

static bool summed(sw_io *io, void *state, void *data) {
    struct state *s = state;
    struct part *p = data;

    (void)io;
    assert(p->all == s && p->sum == 1000 * p->from + 499500);
    s->thread = pthread_self();
    p->sum = -1; /* ours again */
    return ++s->done % 2;
}

static struct state *add_parts(sw_io *io) {
    struct state *s = io->state;

    for (int i = 0; i < PARTS; i++) {
        s->parts[i] = (struct part){ .all = s, .from = i };
        assert(sw_io_thread(io, sum, &s->parts[i], summed));
    }
    return s;
}

static bool tick(sw_io *io, void *state) {
    (void)io;
    ((struct state *)state)->ticks++;
    return false;
}

static void test_run(void) {
    struct state s = { 0 };
    sw_io io = { .loop = &loop, .state = &s };
    int64_t end = io_now() + 5000;

    assert(!loop.work_join);
    add_parts(&io);
    while (s.done < PARTS && io_now() < end)
        turn(1000);
    assert(s.done == PARTS && !loop.ops);
    assert(pthread_equal(s.thread, pthread_self()));
    for (int i = 0; i < PARTS; i++)
        assert(!pthread_equal(s.parts[i].thread, pthread_self()));

    /* The wake-up is what ends the wait, also the second time round. */
    for (int i = 0; i < 20; i++) {
        s.done = 0;
        int64_t start = io_now();
        assert(sw_io_thread(&io, sum, &s.parts[1], summed));
        while (!s.done)
            turn(3000);
        assert(io_now() - start < 1000);
    }
    /* Then the loop sleeps. */
    int turns = 0;
    end = io_now() + 50;
    while (io_now() < end) {
        turn((int)(end - io_now()));
        turns++;
    }
    assert(turns < 10);
}

/* Runs until it is told to stop, or let go. */
static void hold(sw_thread *work, void *data) {
    atomic_fetch_add(&running, 1);
    while (!go && !(*(bool *)data && sw_thread_cancelled(work)))
        usleep(200);
    *(bool *)data = false; /* still there? ASan and TSan look */
    atomic_fetch_add(&returned, 1);
}

static bool held(sw_io *io, void *state, void *data) {
    (void)io;
    (void)state;
    assert(!*(bool *)data);
    called++;
    return true;
}

static void cleanup(void *state) {
    (void)state;
    cleaned++;
}

static void release(sw_io *io) {
    free(io->state);
    released++;
}

/* As a run of a sw_task: memory that goes with the scope. */
static sw_io *open_hold(sw_io *parent, bool listens) {
    bool *state = malloc(sizeof *state);
    sw_io *io = io_child(parent, state);

    assert(state && io);
    *state = listens;
    io->release = release;
    sw_io_cleanup(io, cleanup);
    assert(sw_io_thread(io, hold, state, held));
    return io;
}

static void drain(void) {
    int64_t end = io_now() + 5000;

    while (loop.scopes && io_now() < end)
        turn(1000);
    assert(!loop.scopes && !loop.ops);
}

static void test_retire(void) {
    struct state s = { 0 };
    sw_io io = { .loop = &loop, .state = &s };

    /* One that listens, one that doesn't, which must outlive its scope. */
    clear();
    sw_io *a = open_hold(&io, true), *b = open_hold(&io, false);
    until(&running, 2);
    int64_t start = io_now();
    io_retire(a);
    io_retire(b);
    assert(io_now() - start < 500 && !released);
    until(&returned, 1);
    while (released < 1)
        turn(1000);
    for (int i = 0; i < 5; i++)
        turn(2);
    assert(cleaned == 1 && released == 1 && returned == 1);
    /* The window goes on meanwhile. */
    int id = sw_io_every(&io, 2, tick);
    while (s.ticks < 5)
        turn(100);
    sw_io_cancel(&io, id);
    go = true;
    drain();
    assert(cleaned == 2 && released == 2 && !called);

    /* Finished, but not heard of yet. */
    clear();
    go = true;
    a = open_hold(&io, false);
    until(&returned, 1);
    io_retire(a);
    drain();
    assert(released == 1 && !called);
}

/* Each has its own thread, so none waits for another. */
static void test_many(void) {
    enum { MANY = 40 };
    int state = 0;
    sw_io io = { .loop = &loop, .state = &state };
    sw_io *all[MANY];

    clear();
    for (int i = 0; i < MANY; i++)
        all[i] = open_hold(&io, false);
    until(&running, MANY);
    assert(!returned);
    go = true;
    int64_t end = io_now() + 5000;
    while (called < MANY && io_now() < end)
        turn(1000);
    assert(called == MANY && !released);
    for (int i = 0; i < MANY; i++)
        io_retire(all[i]);
    drain();
    assert(released == MANY);
}

/* Without a thread to be had, it says so and leaves nothing. */
static void test_no_thread(void) {
    bool state = false;
    sw_io io = { .loop = &loop, .state = &state };
    pthread_attr_t normal, huge;

    assert(pthread_getattr_default_np(&normal) == 0);
    assert(pthread_getattr_default_np(&huge) == 0);
    assert(pthread_attr_setstacksize(&huge, (size_t)1 << 46) == 0);
    assert(pthread_setattr_default_np(&huge) == 0);
    clear();
    assert(!sw_io_thread(&io, hold, &state, held) && !loop.ops);
    assert(pthread_setattr_default_np(&normal) == 0);
    pthread_attr_destroy(&normal);
    pthread_attr_destroy(&huge);
}

/* These give the memory back, so they wait. */
static void test_cancel(void) {
    bool listens = true;
    sw_io io = { .loop = &loop, .state = &listens };

    clear();
    int id = sw_io_thread(&io, hold, &listens, held);
    until(&running, 1);
    sw_io_cancel(&io, id);
    assert(returned == 1 && !loop.ops && !listens);
    sw_io_cancel(&io, id);

    clear();
    listens = true;
    sw_io *module = sw_io_open(&io, &listens, NULL, NULL);
    open_hold(module, true);
    assert(sw_io_thread(module, hold, &listens, held));
    until(&running, 2);
    sw_io_close(module);
    assert(returned == 2 && released == 1 && !loop.scopes && !loop.ops);

    /* The end of sw_run, with some running, leaving and waiting. */
    clear();
    for (int i = 0; i < 30; i++) {
        sw_io *child = open_hold(&io, true);
        if (i % 3 == 0)
            io_retire(child);
    }
    until(&running, 1);
    io_loop_close(&loop);
    assert(released == 30 && cleaned == 30 && running == returned && !called);
    assert(!loop.work_join);
    assert(io_loop_open(&loop) == 0);
}

/* Each with a part that no other thread has. */
static bool start_two(sw_io *io, void *state, void *data) {
    struct part *parts = ((struct state *)state)->parts;

    (void)data;
    called++;
    if (called < 20) {
        assert(sw_io_thread(io, sum, &parts[called], start_two));
        if (called % 4 == 0)
            assert(sw_io_thread(io, sum, &parts[50 + called], start_two));
    }
    return false;
}

/* From its own callback, and one that ends the scope. */
static bool end_scope(sw_io *io, void *state, void *data) {
    (void)state;
    (void)data;
    called++;
    io_retire(io);
    assert(!sw_io_thread(io, sum, data, start_two));
    return false;
}

static void test_again(void) {
    struct state *s = calloc(1, sizeof *s);
    sw_io io = { .loop = &loop, .state = s };

    clear();
    sw_io *child = io_child(&io, s);
    assert(sw_io_thread(child, sum, &s->parts[0], start_two));
    while (loop.ops)
        turn(1000);
    assert(called >= 20);
    clear();
    child->release = release;
    assert(sw_io_thread(child, sum, &s->parts[0], end_scope));
    assert(sw_io_thread(child, sum, &s->parts[1], end_scope));
    drain();
    assert(called == 1 && released == 1);
}

/* Reports on the way. */
struct note {
    int thread, number;
};
struct notes {
    int counts[4], ended;
    int ids[4];
    bool cancel;
};

static struct notes heard;

static void on_note(sw_io *io, const void *event) {
    const struct note *n = event;

    if (io->closing)
        return; /* as sw_task_notify */
    assert(n->number == heard.counts[n->thread]++);
    if (heard.cancel && n->number == 10)
        io_retire(io);
}

static void tell_many(sw_thread *work, void *data) {
    int thread = *(int *)data;

    for (int i = 0; i < 20000; i++)
        sw_thread_notify(work, &(struct note){ .thread = thread, .number = i });
}

static bool told(sw_io *io, void *state, void *data) {
    (void)io;
    (void)state;
    assert(heard.counts[*(int *)data] == 20000);
    heard.ended++;
    return true;
}

/* Says one thing, then waits to be let go. */
static void tell_and_hold(sw_thread *work, void *data) {
    (void)data;
    sw_thread_notify(work, &(struct note){ 0 });
    while (!go && !sw_thread_cancelled(work))
        usleep(200);
    for (int i = 1; i < 5; i++)
        sw_thread_notify(work, &(struct note){ .number = i });
    atomic_fetch_add(&returned, 1);
}

static bool told_five(sw_io *io, void *state, void *data) {
    (void)io;
    (void)state;
    (void)data;
    assert(heard.counts[0] == 5);
    called++;
    return true;
}

static void test_notify(void) {
    int threads[4] = { 0, 1, 2, 3 };
    sw_io io = { .loop = &loop, .state = threads, .notify = on_note };

    /* In order, and all before the end. */
    heard = (struct notes){ 0 };
    for (int i = 0; i < 4; i++)
        assert(sw_io_thread(&io, tell_many, &threads[i], told));
    while (heard.ended < 4)
        turn(1000);
    assert(!loop.ops);

    /* Heard while the function goes on, and without waiting. */
    clear();
    heard = (struct notes){ 0 };
    int64_t start = io_now();
    assert(sw_io_thread(&io, tell_and_hold, NULL, told_five));
    while (!heard.counts[0])
        turn(3000);
    assert(io_now() - start < 1000 && !returned && !called);
    go = true;
    while (!called)
        turn(3000);

    /* One of them ends the scope: nothing more is heard. */
    heard = (struct notes){ .cancel = true };
    sw_io *child = io_child(&io, threads);
    child->notify = on_note;
    assert(sw_io_thread(child, tell_many, &threads[0], told));
    drain();
    assert(heard.counts[0] == 11 && !heard.ended);

    /* Cancelled with some waiting: ASan finds what isn't freed. */
    clear();
    heard = (struct notes){ 0 };
    go = true;
    int id = sw_io_thread(&io, tell_and_hold, NULL, told_five);
    until(&returned, 1);
    sw_io_cancel(&io, id);
    turn(2);
    assert(!heard.counts[0] && !called && !loop.ops);
}

static _Atomic int signals;

static void on_signal(int number) {
    (void)number;
    signals++;
}

static void look_at_signals(sw_thread *work, void *data) {
    sigset_t blocked;

    (void)work;
    pthread_sigmask(SIG_SETMASK, NULL, &blocked);
    *(bool *)data = !sigismember(&blocked, SIGUSR1);
}

static void test_signals(void) {
    bool open = true;
    sw_io io = { .loop = &loop, .state = &open };
    sigset_t mine;

    clear();
    signal(SIGUSR1, on_signal);
    assert(sw_io_thread(&io, look_at_signals, &open, held));
    while (!called)
        turn(1000);
    pthread_sigmask(SIG_SETMASK, NULL, &mine);
    assert(!open && !sigismember(&mine, SIGUSR1));
}

/* A shot has no ring and no threads, but the same results each time. */
static void test_shot(void) {
    struct io_loop headless = { 0 };
    static struct state s;
    sw_io io = { .loop = &headless, .state = &s };

    add_parts(&io);
    assert(!headless.work_join && !s.done && io_tick(&headless));
    assert(s.done == PARTS && !headless.ops && !headless.work_join);
    assert(pthread_equal(s.parts[0].thread, pthread_self()));
    int id = sw_io_thread(&io, sum, &s.parts[0], summed);
    sw_io_cancel(&io, id);
    assert(!headless.ops);
    int thread = 0;
    io.notify = on_note;
    heard = (struct notes){ 0 };
    assert(sw_io_thread(&io, tell_many, &thread, told));
    assert(io_tick(&headless) && heard.ended == 1 && !headless.ops);
    assert(sw_io_thread(&io, sum, &s.parts[0], summed));
    io_loop_close(&headless);
    assert(s.done == PARTS);
}

int main(void) {
    test_shot();
    int error = io_loop_open(&loop);
    if (error) {
        printf("work-test: no io_uring here (%s); tested shots only\n",
               strerror(-error));
        return 0;
    }
    assert(pipe2(display, O_CLOEXEC) == 0);
    test_run();
    test_retire();
    test_many();
    test_no_thread();
    test_cancel();
    test_again();
    test_signals();
    test_notify();
    io_loop_close(&loop);
    puts("work-test: ok");
    return 0;
}
