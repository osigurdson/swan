#ifndef SWAN_CLIPBOARD_H
#define SWAN_CLIPBOARD_H
#include "ui.h"
#include <wayland-client.h>

struct clipboard {
    struct wl_data_device_manager *manager;
    struct wl_seat *seat;
    struct wl_data_device *device;
    struct wl_data_offer *selection;
    struct wl_data_source *source;
    const char *mime;
    char *copy, *incoming;
    size_t received, room;
    int fd, read; /* the pipe, and the sw_io_read on it */
    uint64_t target;
    bool many; /* does the target take more than one line? */
    sw_io *io; /* its state is the window */
    bool (*pasted)(sw_io *io, void *window, ptrdiff_t n);
};
/* If it isn't open yet, and there is a seat. */
void clipboard_open(struct clipboard *c);
void clipboard_close(struct clipboard *c);
bool clipboard_copy(void *data, uint32_t serial, const char *text, size_t len);
void clipboard_paste(struct clipboard *c, uint64_t target, bool many);
/* Finish a read from c->pasted. True if the text field changed. */
bool clipboard_read(struct clipboard *c, sw_ui *ui, ptrdiff_t n);
#endif
