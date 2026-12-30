/* Plain text on Wayland's regular clipboard. Use version 1 of the data
 * device protocol. Only read a selection in response to a paste command. */
#define _GNU_SOURCE
#include "clipboard.h"
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* The most to copy or paste, and as large as a pipe gets without asking. */
enum { MOST = 1 << 20 };

static const char utf8[] = "text/plain;charset=utf-8";
static const char plain[] = "text/plain";

static void offer_type(void *data, struct wl_data_offer *offer,
                       const char *type) {
    (void)data;
    if (!strcmp(type, utf8))
        wl_data_offer_set_user_data(offer, (void *)utf8);
    else if (!strcmp(type, plain) && !wl_data_offer_get_user_data(offer))
        wl_data_offer_set_user_data(offer, (void *)plain);
}

static const struct wl_data_offer_listener types = { .offer = offer_type };
static void offer(void *data, struct wl_data_device *device,
                  struct wl_data_offer *o) {
    (void)data;
    (void)device;
    wl_data_offer_add_listener(o, &types, NULL);
}

static void selection(void *data, struct wl_data_device *device,
                      struct wl_data_offer *o) {
    (void)device;
    struct clipboard *c = data;
    if (c->selection)
        wl_data_offer_destroy(c->selection);
    c->selection = o;
    c->mime = o ? wl_data_offer_get_user_data(o) : NULL;
}
/* Ignore drag and drop offers. */
static void enter(void *data, struct wl_data_device *device, uint32_t serial,
                  struct wl_surface *surface, wl_fixed_t x, wl_fixed_t y,
                  struct wl_data_offer *o) {
    (void)data;
    (void)device;
    (void)serial;
    (void)surface;
    (void)x;
    (void)y;
    if (o)
        wl_data_offer_destroy(o);
}

static void ignore(void *data, struct wl_data_device *device) {
    (void)data;
    (void)device;
}

static void motion(void *data, struct wl_data_device *device, uint32_t time,
                   wl_fixed_t x, wl_fixed_t y) {
    (void)data;
    (void)device;
    (void)time;
    (void)x;
    (void)y;
}

static const struct wl_data_device_listener listener = {
    .data_offer = offer,
    .selection = selection,
    .enter = enter,
    .motion = motion,
    .leave = ignore,
    .drop = ignore,
};

static void target(void *data, struct wl_data_source *source,
                   const char *type) {
    (void)data;
    (void)source;
    (void)type;
}

static void send_text(void *data, struct wl_data_source *source,
                      const char *type, int fd) {
    (void)source;
    struct clipboard *c = data;
    /* A reader can disappear. Avoid changing the app's SIGPIPE disposition
     * or waiting on another client, which may be this one: make the pipe
     * large enough to take all of it at once. */
    sigset_t mask, old, pending;
    sigemptyset(&mask);
    sigaddset(&mask, SIGPIPE);
    if ((!strcmp(type, utf8) || !strcmp(type, plain)) &&
        fcntl(fd, F_SETFL, O_NONBLOCK) == 0 &&
        sigprocmask(SIG_BLOCK, &mask, &old) == 0) {
        size_t len = strlen(c->copy);
        if (len > PIPE_BUF)
            fcntl(fd, F_SETPIPE_SZ, (int)len);
        sigpending(&pending);
        if (write(fd, c->copy, len) < 0 && errno == EPIPE &&
            !sigismember(&pending, SIGPIPE))
            sigtimedwait(&mask, NULL, &(struct timespec){ 0 });
        sigprocmask(SIG_SETMASK, &old, NULL);
    }
    close(fd);
}

static void cancelled(void *data, struct wl_data_source *source) {
    struct clipboard *c = data;
    wl_data_source_destroy(source);
    c->source = NULL;
    free(c->copy);
    c->copy = NULL;
}

static const struct wl_data_source_listener sender = {
    .target = target,
    .send = send_text,
    .cancelled = cancelled,
};

void clipboard_open(struct clipboard *c) {
    if (c->device || !c->manager || !c->seat)
        return;
    c->device = wl_data_device_manager_get_data_device(c->manager, c->seat);
    wl_data_device_add_listener(c->device, &listener, c);
}

static void stop_reading(struct clipboard *c) {
    if (c->fd < 0)
        return;
    sw_io_cancel(c->io, c->read);
    close(c->fd);
    c->fd = -1;
}

/* Only between reads, since it can move the buffer. */
static bool read_more(struct clipboard *c) {
    if (c->received == c->room) {
        size_t room = c->room ? 2 * c->room : PIPE_BUF;
        char *more = realloc(c->incoming, room + 1);
        if (!more)
            return false;
        c->incoming = more;
        c->room = room;
    }
    c->read = sw_io_read(c->io, c->fd, c->incoming + c->received,
                         c->room - c->received, c->pasted);
    return c->read;
}

/* The event loop is already closed, and its reads with it. */
void clipboard_close(struct clipboard *c) {
    if (c->fd >= 0)
        close(c->fd);
    free(c->incoming);
    if (c->source)
        cancelled(c, c->source);
    if (c->selection)
        wl_data_offer_destroy(c->selection);
    if (c->device)
        wl_data_device_destroy(c->device);
    if (c->manager)
        wl_data_device_manager_destroy(c->manager);
}

bool clipboard_copy(void *data, uint32_t serial, const char *text, size_t len) {
    struct clipboard *c = data;
    /* An app without text fields has nothing to paste into, so it is only
     * opened now. */
    clipboard_open(c);
    if (!c->device || !len || len > MOST)
        return false;
    char *copy = strndup(text, len);
    if (!copy)
        return false;
    if (c->source)
        cancelled(c, c->source);
    c->copy = copy;
    c->source = wl_data_device_manager_create_data_source(c->manager);
    wl_data_source_add_listener(c->source, &sender, c);
    wl_data_source_offer(c->source, utf8);
    wl_data_source_offer(c->source, plain);
    wl_data_device_set_selection(c->device, c->source, serial);
    return true;
}

void clipboard_paste(struct clipboard *c, uint64_t id, bool many) {
    int fds[2];
    if (!id || !c->mime || pipe2(fds, O_CLOEXEC) < 0)
        return;
    stop_reading(c);
    c->received = 0;
    c->fd = fds[0];
    c->target = id;
    c->many = many;
    wl_data_offer_receive(c->selection, c->mime, fds[1]);
    close(fds[1]);
    if (!read_more(c))
        stop_reading(c);
}

/* Take all of it up to MOST bytes, or for a single line only as much as that
 * needs. */
bool clipboard_read(struct clipboard *c, sw_ui *ui, ptrdiff_t n) {
    if (n > 0) {
        const char *new = c->incoming + c->received;
        c->received += (size_t)n;
        if (c->received < MOST &&
            (c->many || (!memchr(new, '\n', (size_t)n) &&
                         !memchr(new, '\r', (size_t)n))) &&
            read_more(c))
            return false;
    }
    char *buf = c->incoming;
    close(c->fd);
    c->fd = -1;
    char *text = NULL;
    if (n >= 0 && ui->focus == c->target) {
        buf[c->received] = 0;
        text = ui_clean_paste(buf, c->many);
    }
    free(c->incoming);
    c->incoming = NULL;
    c->room = 0;
    if (!text)
        return false;
    ui_edit(ui, (struct edit_event){ .op = EDIT_INSERT, .paste = text });
    return true;
}
