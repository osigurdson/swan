/* Channels that Swan empties: on a timer and by wake-ups, with order, bounded
 * turns, cancelling and closing. Waking needs a real ring, as a window has. */
#define _GNU_SOURCE
#include "channel.h"
#include "io.h"
#include <assert.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/eventfd.h>
#include <sys/resource.h>
#include <unistd.h>

struct state {
    int got, next, stop_at, id;
    int ticks, most; /* most messages in one turn */
    bool refill, close;
    sw_channel *ch;
};

static struct io_loop loop;
static int display[2];

static bool turn(int ms) {
    bool ready;

    assert(io_wait(&loop, display[0], ms, &ready) == 0);
    return io_dispatch(&loop);
}

/* However slow the machine is, unless nothing happens for 10 seconds. */
static void run(const int *count, int want) {
    int64_t moved = io_now();

    while (*count < want && io_now() - moved < 10000) {
        int before = *count;
        turn(100);
        if (*count != before)
            moved = io_now();
    }
    assert(*count == want);
}

static bool got(sw_io *io, void *data, const void *message) {
    struct state *s = data;
    int value = *(const int *)message;

    assert(value == s->next && (uintptr_t)message % _Alignof(max_align_t) == 0);
    s->next++;
    s->got++;
    if (s->refill) {
        int again = s->next + (int)s->ch->capacity - 1;
        assert(sw_channel_send(s->ch, &again));
    }
    if (s->got == s->stop_at) {
        if (s->close)
            io_retire(io);
        else
            sw_io_cancel(io, s->id);
    }
    return s->got % 2;
}

static bool tick(sw_io *io, void *data) {
    (void)io;
    ((struct state *)data)->ticks++;
    return false;
}

static void put(sw_channel *ch, int from, int count) {
    for (int i = from; i < from + count; i++)
        assert(sw_channel_send(ch, &i));
}

static void test_refused(void) {
    struct state s = { 0 };
    sw_io io = { .loop = &loop, .state = &s };
    sw_channel *ch = sw_channel_new(int, 4);

    assert(!sw_io_drain(&io, ch, 0, got) && !sw_io_drain(&io, ch, -1, got));
    assert(!sw_io_drain(&io, NULL, 5, got) && !sw_io_listen(&io, NULL, got));
    assert(!loop.ops);
    /* One receiver at a time, of either kind. */
    int id = sw_io_drain(&io, ch, 5, got);
    assert(id && !sw_io_drain(&io, ch, 5, got) && !sw_io_listen(&io, ch, got));
    sw_io_cancel(&io, id);
    assert(!loop.ops);

    /* Without a descriptor to wake us with, nothing is left behind. */
    struct rlimit old, none;
    assert(getrlimit(RLIMIT_NOFILE, &old) == 0);
    none = old;
    none.rlim_cur = 0;
    assert(setrlimit(RLIMIT_NOFILE, &none) == 0);
    assert(!sw_io_listen(&io, ch, got) && !loop.ops && ch->wake < 0);
    assert(setrlimit(RLIMIT_NOFILE, &old) == 0);
    /* Nor in a scope that is on its way out. */
    sw_io *child = io_child(&io, &s);
    io_retire(child);
    assert(!sw_io_listen(child, ch, got) && !sw_io_drain(child, ch, 5, got));
    turn(0);

    id = sw_io_listen(&io, ch, got);
    assert(id);
    sw_io_cancel(&io, id);
    /* Its senders wake it from now on. */
    assert(!sw_io_drain(&io, ch, 5, got) && sw_io_listen(&io, ch, got));
    put(ch, 0, 4);
    run(&s.got, 4);
    io_loop_close(&loop);
    sw_channel_free(ch);
    assert(io_loop_open(&loop) == 0);
}

/* Both kinds, with what differs between them left out. */
static void test_receive(bool listen) {
    struct state s = { 0 };
    sw_io io = { .loop = &loop, .state = &s };
    sw_channel *ch = s.ch = sw_channel_new(int, 500);

    /* Sent before anyone listened, and more than one turn takes. */
    put(ch, 0, 500);
    s.id = listen ? sw_io_listen(&io, ch, got) : sw_io_drain(&io, ch, 5, got);
    assert(s.id && !s.got);
    for (int before = 0; s.got < 500; before = s.got) {
        turn(100);
        if (s.got - before > s.most)
            s.most = s.got - before;
    }
    assert(s.most == 64);
    put(ch, 500, 3);
    run(&s.got, 503);

    /* A queue that is never empty, next to a timer. */
    s.refill = true;
    int id = sw_io_every(&io, 5, tick);
    put(ch, 503, 500);
    run(&s.ticks, 5);
    assert(s.got > 1000);
    s.refill = false;
    run(&s.got, s.got + 500);
    sw_io_cancel(&io, id);

    /* Cancelled by a message: the rest of its batch stays in the queue. */
    s.stop_at = s.got + 3;
    put(ch, s.next, 10);
    run(&s.got, s.stop_at);
    assert(!loop.ops && !ch->attached);
    int value;
    assert(sw_channel_receive(ch, &value) && value == s.next);
    s.next++;

    /* Closed by one, in a scope that gives up its memory. */
    sw_io *child = io_child(&io, &s);
    s.id =
        listen ? sw_io_listen(child, ch, got) : sw_io_drain(child, ch, 5, got);
    s.stop_at = s.got + 2;
    s.close = true;
    run(&s.got, s.stop_at);
    turn(0);
    assert(!loop.ops && !loop.scopes && !ch->attached);

    /* The channel can go as soon as it is cancelled from outside, even if its
     * poll is still with the kernel and a wake-up is on its way. */
    s.stop_at = 0;
    child = io_child(&io, &s);
    s.next = 0;
    while (sw_channel_receive(ch, &value)) {
    }
    assert(listen ? sw_io_listen(child, ch, got)
                  : sw_io_drain(child, ch, 1000, got));
    for (int i = 0; i < 3; i++)
        turn(2);
    int before = s.got;
    put(ch, 0, 1);
    io_retire(child);
    sw_channel_free(ch);
    while (loop.scopes)
        turn(100);
    assert(s.got == before && !loop.ops);
}

/* Idle, but awake at once for a message, and several sends are one wake-up. */
static void test_wake(void) {
    struct state s = { 0 };
    sw_io io = { .loop = &loop, .state = &s };
    sw_channel *ch = sw_channel_new(int, 100);

    assert(sw_io_listen(&io, ch, got));
    turn(0);
    turn(0);
    int turns = 0;
    int64_t end = io_now() + 60;
    while (io_now() < end) {
        turn((int)(end - io_now()));
        turns++;
    }
    assert(turns < 10);
    put(ch, 0, 50);
    eventfd_t wakes;
    assert(eventfd_read(ch->wake, &wakes) == 0 && wakes == 1);
    assert(eventfd_write(ch->wake, 1) == 0);
    int64_t start = io_now();
    run(&s.got, 50);
    assert(io_now() - start < 1000);
    io_loop_close(&loop);
    sw_channel_free(ch);
    assert(io_loop_open(&loop) == 0);
}

/* A thread that sends in bursts, faster and slower than the loop receives. */
enum { SENT = 60000 };

static void *produce(void *data) {
    sw_channel *ch = data;
    unsigned random = 1;

    for (int i = 0; i < SENT;) {
        random = random * 1103515245u + 12345u;
        for (unsigned n = random >> 16 & 15; n && i < SENT; n--) {
            while (!sw_channel_send(ch, &i))
                sched_yield();
            i++;
        }
        if ((random >> 20 & 7) == 0)
            for (volatile unsigned n = random >> 18 & 4095; n; n--) {
            }
        if ((random >> 24 & 63) == 0)
            usleep(20);
    }
    return NULL;
}

static void test_thread(bool listen) {
    struct state s = { 0 };
    sw_io io = { .loop = &loop, .state = &s };
    sw_channel *ch = sw_channel_new(int, 37);
    pthread_t thread;

    assert(listen ? sw_io_listen(&io, ch, got) : sw_io_drain(&io, ch, 1, got));
    assert(pthread_create(&thread, NULL, produce, ch) == 0);
    run(&s.got, SENT);
    assert(pthread_join(thread, NULL) == 0);
    io_loop_close(&loop);
    sw_channel_free(ch);
    assert(io_loop_open(&loop) == 0);
}

/* A thread that sends a few and waits until they have arrived. So if a wake-up
 * is lost, nothing comes after it to make up for that, and both wait in vain.
 * The pause between two messages varies, to hit the moment in which the loop
 * has seen an empty queue but isn't waiting yet. */
enum { ROUNDS = 40000 };
static _Atomic int arrived;

static bool got_one(sw_io *io, void *data, const void *message) {
    bool redraw = got(io, data, message);

    arrived = ((struct state *)data)->got;
    return redraw;
}

static void *take_turns(void *data) {
    for (int i = 0; i < 2 * ROUNDS;) {
        assert(sw_channel_send(data, &i));
        i++;
        for (volatile int n = i / 2 % 400; n; n--) {
        }
        assert(sw_channel_send(data, &i));
        i++;
        while (arrived < i)
            sched_yield();
    }
    return NULL;
}

static void test_no_lost_wake(void) {
    struct state s = { 0 };
    sw_io io = { .loop = &loop, .state = &s };
    sw_channel *ch = sw_channel_new(int, 2);
    pthread_t thread;

    assert(sw_io_listen(&io, ch, got_one));
    assert(pthread_create(&thread, NULL, take_turns, ch) == 0);
    run(&s.got, 2 * ROUNDS);
    assert(pthread_join(thread, NULL) == 0);
    io_loop_close(&loop);
    sw_channel_free(ch);
    assert(io_loop_open(&loop) == 0);
}

/* A shot has no ring. It shows what was already sent. */
static void test_shot(void) {
    struct io_loop headless = { 0 };
    struct state s = { 0 };
    sw_io io = { .loop = &headless, .state = &s };
    sw_channel *a = sw_channel_new(int, 8), *b = sw_channel_new(int, 8);

    put(a, 0, 3);
    assert(sw_io_drain(&io, a, 1000, got));
    assert(io_tick(&headless) && s.got == 3);
    s.next = 0;
    put(b, 0, 3);
    assert(sw_io_listen(&io, b, got));
    io_tick(&headless);
    assert(s.got == 6);
    io_loop_close(&headless);
    sw_channel_free(a);
    sw_channel_free(b);
}

int main(void) {
    test_shot();
    int error = io_loop_open(&loop);
    if (error) {
        printf("channel-io-test: no io_uring here (%s); skipped the rest\n",
               strerror(-error));
        return 0;
    }
    assert(pipe2(display, O_CLOEXEC) == 0);
    test_refused();
    test_receive(false);
    test_receive(true);
    test_wake();
    test_thread(false);
    test_thread(true);
    test_no_lost_wake();
    io_loop_close(&loop);
    puts("channel-io-test: ok");
    return 0;
}
