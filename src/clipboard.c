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

static const char utf8[] = "text/plain;charset=utf-8";
static const char plain[] = "text/plain";

static void offer_type(void *data, struct wl_data_offer *offer,
		       const char *type)
{
	(void)data;
	if (!strcmp(type, utf8))
		wl_data_offer_set_user_data(offer, (void *)utf8);
	else if (!strcmp(type, plain) && !wl_data_offer_get_user_data(offer))
		wl_data_offer_set_user_data(offer, (void *)plain);
}

static const struct wl_data_offer_listener types = { .offer = offer_type };
static void offer(void *data, struct wl_data_device *device,
		  struct wl_data_offer *o)
{
	(void)data;
	(void)device;
	wl_data_offer_add_listener(o, &types, NULL);
}

static void selection(void *data, struct wl_data_device *device,
		      struct wl_data_offer *o)
{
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
		  struct wl_data_offer *o)
{
	(void)data;
	(void)device;
	(void)serial;
	(void)surface;
	(void)x;
	(void)y;
	if (o)
		wl_data_offer_destroy(o);
}

static void ignore(void *data, struct wl_data_device *device)
{
	(void)data;
	(void)device;
}

static void motion(void *data, struct wl_data_device *device, uint32_t time,
		   wl_fixed_t x, wl_fixed_t y)
{
	(void)data;
	(void)device;
	(void)time;
	(void)x;
	(void)y;
}

static const struct wl_data_device_listener listener = { .data_offer = offer,
							 .selection = selection,
							 .enter = enter,
							 .motion = motion,
							 .leave = ignore,
							 .drop = ignore };

static void target(void *data, struct wl_data_source *source, const char *type)
{
	(void)data;
	(void)source;
	(void)type;
}

static void send_text(void *data, struct wl_data_source *source,
		      const char *type, int fd)
{
	(void)source;
	struct clipboard *c = data;
	/* A reader can disappear. Avoid changing the app's SIGPIPE disposition
	 * or waiting on another client. One short line fits in a pipe write. */
	sigset_t mask, old, pending;
	sigemptyset(&mask);
	sigaddset(&mask, SIGPIPE);
	if ((!strcmp(type, utf8) || !strcmp(type, plain)) &&
	    fcntl(fd, F_SETFL, O_NONBLOCK) == 0 &&
	    sigprocmask(SIG_BLOCK, &mask, &old) == 0) {
		sigpending(&pending);
		if (write(fd, c->copy, strlen(c->copy)) < 0 && errno == EPIPE &&
		    !sigismember(&pending, SIGPIPE))
			sigtimedwait(&mask, NULL, &(struct timespec){ 0 });
		sigprocmask(SIG_SETMASK, &old, NULL);
	}
	close(fd);
}

static void cancelled(void *data, struct wl_data_source *source)
{
	struct clipboard *c = data;
	wl_data_source_destroy(source);
	c->source = NULL;
	free(c->copy);
	c->copy = NULL;
}

static const struct wl_data_source_listener sender = { .target = target,
						       .send = send_text,
						       .cancelled = cancelled };

void clipboard_open(struct clipboard *c, struct wl_seat *seat)
{
	c->device = wl_data_device_manager_get_data_device(c->manager, seat);
	wl_data_device_add_listener(c->device, &listener, c);
}

void clipboard_close(struct clipboard *c)
{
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

bool clipboard_copy(void *data, uint32_t serial, const char *text, size_t len)
{
	struct clipboard *c = data;
	if (!c->device || !len || len > PIPE_BUF)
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

void clipboard_paste(struct clipboard *c, uint64_t id)
{
	int fds[2];
	if (!id || !c->mime || pipe2(fds, O_CLOEXEC) < 0)
		return;
	if (c->fd >= 0)
		close(c->fd);
	if (!c->incoming)
		c->incoming = malloc(PIPE_BUF + 1);
	if (!c->incoming) {
		close(fds[0]);
		close(fds[1]);
		c->fd = -1;
		return;
	}
	c->received = 0;
	c->fd = fds[0];
	c->target = id;
	wl_data_offer_receive(c->selection, c->mime, fds[1]);
	close(fds[1]);
}

/* Called only after poll reports data. Take a single line up to PIPE_BUF. */
bool clipboard_read(struct clipboard *c, struct swan_ui *ui)
{
	char *buf = c->incoming;
	ssize_t n = read(c->fd, buf + c->received, PIPE_BUF - c->received);
	if (n < 0 && errno == EINTR)
		return false;
	if (n > 0) {
		c->received += (size_t)n;
		if (c->received < PIPE_BUF && !memchr(buf, '\n', c->received) &&
		    !memchr(buf, '\r', c->received))
			return false;
	}
	close(c->fd);
	c->fd = -1;
	if (n < 0 || ui->focus != c->target)
		return false;
	buf[c->received] = 0;
	const char *p = buf;
	char *out = buf;
	while (*p && *p != '\r' && *p != '\n') {
		const char *start = p;
		uint32_t cp = utf8_next(&p);
		if (cp < 32 || cp == 127 || (cp == 0xfffd && p - start == 1))
			continue;
		memmove(out, start, (size_t)(p - start));
		out += p - start;
	}
	if (out == buf)
		return false;
	*out = 0;
	ui_edit(ui, (struct edit_event){ .op = EDIT_INSERT, .paste = buf });
	c->incoming = NULL;
	return true;
}
