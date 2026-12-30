/* Standalone SPSC queue, including a producer running on another thread. */
#include "swan.h"
#include <assert.h>
#include <pthread.h>
#include <sched.h>
#include <stdio.h>

static void check_capacity(size_t capacity) {
    sw_channel *ch = sw_channel_new(unsigned, capacity);
    assert(ch);
    for (unsigned i = 0; i < 100; i++) {
        unsigned out = 42;
        assert(!sw_channel_receive(ch, &out));
        assert(out == 42);
        for (unsigned j = 0; j < capacity; j++) {
            unsigned value = i + j;
            assert(sw_channel_send(ch, &value));
        }
        assert(!sw_channel_send(ch, &out));
        for (unsigned j = 0; j < capacity; j++) {
            assert(sw_channel_receive(ch, &out));
            assert(out == i + j);
        }
    }
    sw_channel_free(ch);
}

enum { COUNT = 200000 };

struct message {
    unsigned sequence, check[24];
};

static void *produce(void *data) {
    sw_channel *ch = data;
    for (unsigned i = 0; i < COUNT; i++) {
        struct message m = { .sequence = i };
        for (unsigned j = 0; j < 24; j++)
            m.check[j] = ~(i + j);
        while (!sw_channel_send(ch, &m))
            sched_yield();
        if (i % 503 == 0)
            sched_yield();
    }
    return NULL;
}

static void check_concurrent(void) {
    sw_channel *ch = sw_channel_new(struct message, 17);
    assert(ch);
    pthread_t thread;
    assert(pthread_create(&thread, NULL, produce, ch) == 0);
    struct message m;
    for (unsigned i = 0; i < COUNT; i++) {
        if (i % 307 == 0)
            sched_yield();
        while (!sw_channel_receive(ch, &m))
            sched_yield();
        assert(m.sequence == i);
        for (unsigned j = 0; j < 24; j++)
            assert(m.check[j] == ~(i + j));
    }
    assert(pthread_join(thread, NULL) == 0);
    assert(!sw_channel_receive(ch, &m));
    sw_channel_free(ch);
}

int main(void) {
    assert(!sw_channel_new_bytes(0, 1));
    assert(!sw_channel_new(int, 0));
    assert(!sw_channel_new(char, SIZE_MAX));
    assert(!sw_channel_new_bytes(SIZE_MAX, 1));
    assert(!sw_channel_new(int, SIZE_MAX / sizeof(int)));
    check_capacity(1);
    check_capacity(2);
    check_capacity(7);
    check_concurrent();
    puts("channel-test: ok");
}
