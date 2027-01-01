/* Swan can consume a channel on a timer or when the sender wakes the ring.
 * The registration belongs to an I/O scope. The channel belongs to the app. */
#define _GNU_SOURCE
#include "channel.h"
#include "io.h"
#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <sys/eventfd.h>
#include <unistd.h>

struct channel_listener {
    sw_channel *ch;
    sw_channel_fn fn;
    int id;
    _Alignas(max_align_t) unsigned char message[];
};

/* Only called through a pointer, which GCC would otherwise guess in swan-all.c,
 * so that every app linked it. */
#if defined(__GNUC__) && !defined(__clang__)
#define CHANNEL_OPTIONAL __attribute__((noipa))
#else
#define CHANNEL_OPTIONAL
#endif

CHANNEL_OPTIONAL static void channel_detach(void *data) {
    struct channel_listener *l = data;
    atomic_store(&l->ch->armed, false);
    l->ch->attached = false;
    free(l);
}

CHANNEL_OPTIONAL static bool channel_dispatch(sw_io *io, void *data) {
    struct channel_listener *l = data;
    sw_channel *ch = l->ch;
    bool redraw = false;
    if (ch->wake >= 0) {
        eventfd_t count;
        while (eventfd_read(ch->wake, &count) < 0 && errno == EINTR) {
        }
    }

    /* Keep turns bounded even if the sender never stops. */
    for (int i = 0; i < 64 && sw_channel_receive(ch, l->message); i++) {
        redraw |= l->fn(io, io->state, l->message);
        if (!io_active(io, l->id))
            return redraw;
    }

    if (ch->wake < 0) {
        if (atomic_load_explicit(&ch->head, memory_order_relaxed) !=
            atomic_load_explicit(&ch->tail, memory_order_acquire))
            io_again(io, l->id); /* don't fall behind a deep queue */
    } else {
        /* A producer either sees armed and wakes us, or its publication is
         * visible here. In the latter case continue on the next turn. */
        atomic_exchange_explicit(&ch->armed, true, memory_order_acq_rel);
        if (atomic_load_explicit(&ch->head, memory_order_relaxed) !=
            atomic_load_explicit(&ch->tail, memory_order_acquire)) {
            atomic_store(&ch->armed, false);
            io_again(io, l->id);
        }
    }
    return redraw;
}

static int channel_attach(sw_io *io, sw_channel *ch, int ms, sw_channel_fn fn) {
    if (!io || !ch || !fn || ch->attached ||
        ch->size > SIZE_MAX - sizeof(struct channel_listener))
        return 0;
    struct channel_listener *l = malloc(sizeof *l + ch->size);
    if (!l)
        return 0;
    l->ch = ch;
    l->fn = fn;

    int fd = -1;
    bool first = !ms && ch->wake < 0;
    if (!ms) {
        if (first)
            ch->wake = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
        /* The ring owns its copy until the last POLLIN retires, even if
         * the app has detached and freed the channel in the meantime. */
        if (ch->wake < 0 || (fd = fcntl(ch->wake, F_DUPFD_CLOEXEC, 0)) < 0)
            goto fail;
    }
    l->id = io_source(io, l, fd, ms, channel_dispatch, channel_detach);
    if (!l->id)
        goto fail;
    ch->attached = true;
    if (!ms)
        io_again(io, l->id); /* include messages sent before registration */
    return l->id;

fail:
    if (fd >= 0)
        close(fd);
    if (first && ch->wake >= 0) {
        close(ch->wake);
        ch->wake = -1;
    }
    free(l);
    return 0;
}

int sw_io_drain(sw_io *io, sw_channel *ch, int ms, sw_channel_fn fn) {
    if (ms <= 0 || !ch || ch->wake >= 0)
        return 0;
    return channel_attach(io, ch, ms, fn);
}

int sw_io_listen(sw_io *io, sw_channel *ch, sw_channel_fn fn) {
    return channel_attach(io, ch, 0, fn);
}
