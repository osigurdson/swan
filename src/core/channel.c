/* A single producer and single consumer share a circular buffer. Leave one
 * extra slot empty so equal indices always mean empty, even at capacity 1. */
#include "swan.h"
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>

struct sw_channel {
    size_t size, capacity;
    _Atomic size_t head, tail;
    unsigned char slots[];
};

sw_channel *sw_channel_new_bytes(size_t size, size_t capacity) {
    if (!size || !capacity || capacity == SIZE_MAX ||
        size > (SIZE_MAX - sizeof(sw_channel)) / (capacity + 1))
        return NULL;
    sw_channel *ch = malloc(sizeof *ch + (capacity + 1) * size);
    if (!ch)
        return NULL;
    ch->size = size;
    ch->capacity = capacity;
    atomic_init(&ch->head, 0);
    atomic_init(&ch->tail, 0);
    if (!atomic_is_lock_free(&ch->head) || !atomic_is_lock_free(&ch->tail)) {
        free(ch);
        return NULL;
    }
    return ch;
}

bool sw_channel_send(sw_channel *ch, const void *message) {
    size_t tail = atomic_load_explicit(&ch->tail, memory_order_relaxed);
    size_t next = tail == ch->capacity ? 0 : tail + 1;
    if (next == atomic_load_explicit(&ch->head, memory_order_acquire))
        return false;
    memcpy(ch->slots + tail * ch->size, message, ch->size);
    /* Publish only after the whole message is in place. */
    atomic_store_explicit(&ch->tail, next, memory_order_release);
    return true;
}

bool sw_channel_receive(sw_channel *ch, void *out) {
    size_t head = atomic_load_explicit(&ch->head, memory_order_relaxed);
    if (head == atomic_load_explicit(&ch->tail, memory_order_acquire))
        return false;
    memcpy(out, ch->slots + head * ch->size, ch->size);
    /* The producer may reuse this slot once the copy has finished. */
    size_t next = head == ch->capacity ? 0 : head + 1;
    atomic_store_explicit(&ch->head, next, memory_order_release);
    return true;
}

void sw_channel_free(sw_channel *ch) {
    free(ch);
}
