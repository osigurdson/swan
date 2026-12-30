#ifndef SWAN_CHANNEL_H
#define SWAN_CHANNEL_H

#include "swan.h"
#include <stdatomic.h>

struct sw_channel {
    size_t size, capacity;
    _Atomic size_t head, tail;

    /* One consumer. Only sw_io_listen enables wake-ups, before the producer
     * starts. Its fd stays valid until the producer stops and the owner frees
     * the channel. */
    bool attached;
    int wake;
    _Atomic bool armed;

    unsigned char slots[];
};

#endif
