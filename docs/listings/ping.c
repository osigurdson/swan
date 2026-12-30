/* Show what a command prints, as it prints it. */
#define _POSIX_C_SOURCE 200809L
#include "swan.h"
#include <stdio.h>
#include <string.h>

struct ping {
    int fd;
    char buf[256];  /* the kernel writes here */
    char text[257]; /* and draw reads here */
};

static bool got(sw_io *io, void *data, ptrdiff_t n) {
    struct ping *p = data;
    if (n <= 0)
        return false; /* it ended, or failed */
    memcpy(p->text, p->buf, (size_t)n);
    p->text[n] = 0;
    sw_io_read(io, p->fd, p->buf, sizeof p->buf, got);
    return true;
}

static void start(sw_io *io, void *data) {
    struct ping *p = data;
    FILE *command = popen("ping localhost", "r");
    if (!command)
        return;
    p->fd = fileno(command);
    sw_io_read(io, p->fd, p->buf, sizeof p->buf, got);
}

static void draw(sw_ui *ui, void *data) {
    struct ping *p = data;
    sw_label(ui, p->text[0] ? p->text : "Waiting...");
}

int main(void) {
    struct ping ping = { 0 };
    sw_app app = {
        .name = "ping",
        .width = 420,
        .height = 80,
        .state = &ping,
        .draw = draw,
        .start = start,
    };
    return sw_run(&app);
}
