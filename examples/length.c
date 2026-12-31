/* Read a file a piece at a time and show its length. The file is this program,
 * which is always there and takes many reads. */
#include "swan.h"
#include <fcntl.h>
#include <stdio.h>
#include <unistd.h>

/* All about one run. The kernel writes into buf, and draw shows length. */
struct load {
    int fd;
    long long length;
    char buf[65536];
};

static void close_file(void *state) {
    struct load *l = state;
    close(l->fd);
}

/* n bytes have arrived in buf, or 0 at the end of the file. */
static bool got(sw_io *io, void *state, ptrdiff_t n) {
    struct load *l = state;

    l->length += n;
    if (n == 0)
        sw_task_done(io);
    return true; /* draw again */
}

/* The task starts here. */
static bool load(sw_io *io, void *state) {
    struct load *l = state;

    l->fd = open("/proc/self/exe", O_RDONLY);
    if (l->fd < 0) {
        sw_task_fail(io, "Couldn't open it");
        return true;
    }
    sw_io_cleanup(io, close_file);
    sw_io_stream(io, l->fd, l->buf, sizeof l->buf, got);
    return true;
}

static void draw(sw_ui *ui, void *data) {
    (void)data;
    sw_task *task = sw_task(ui, struct load, .max_fps = 5);
    const struct load *l = task->state;
    char text[64];

    if (sw_btn(ui, "Load"))
        sw_task_run(task, load, NULL);
    if (task->status == SW_TASK_ERROR) {
        sw_label(ui, task->error, sw_s.text.error);
    } else if (task->status != SW_TASK_IDLE) {
        snprintf(text, sizeof text, "%lld bytes", l->length);
        sw_label(ui, text);
    }
}

int main(void) {
    return sw_run(&(sw_app){
        .name = "length", .width = 300, .height = 100, .draw = draw });
}
