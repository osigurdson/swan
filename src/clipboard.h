#ifndef SWAN_CLIPBOARD_H
#define SWAN_CLIPBOARD_H
#include "ui.h"
#include <wayland-client.h>

struct clipboard {
	struct wl_data_device_manager *manager;
	struct wl_data_device *device;
	struct wl_data_offer *selection;
	struct wl_data_source *source;
	const char *mime;
	char *copy, *incoming;
	size_t received;
	int fd;
	uint64_t target;
};
void clipboard_open(struct clipboard *c, struct wl_seat *seat);
void clipboard_close(struct clipboard *c);
bool clipboard_copy(void *data, uint32_t serial, const char *text, size_t len);
void clipboard_paste(struct clipboard *c, uint64_t target);
bool clipboard_read(struct clipboard *c, struct swan_ui *ui);
#endif
