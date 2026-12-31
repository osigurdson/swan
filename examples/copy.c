/* Copy a file a piece at a time: read, write, then read again. The file is this
 * program, and the copy has no name, so it is gone when it is closed. */
#define _GNU_SOURCE
#include "swan.h"
#include <fcntl.h>
#include <stdio.h>
#include <sys/stat.h>
#include <unistd.h>

/* All about one run. */
struct copy {
    int from, to;
    long long size, copied;
    char buf[65536];
};

/* Declared first, as reading and writing take turns: each starts the other. */
static bool got(sw_io *io, void *state, ptrdiff_t n);

static void read_next(sw_io *io, struct copy *c) {
    sw_io_read(io, c->from, c->buf, sizeof c->buf, got);
}

/* All n bytes are written, so buf is free for the next piece. */
static bool written(sw_io *io, void *state, ptrdiff_t n) {
    struct copy *c = state;

    c->copied += n;
    read_next(io, c);
    return true; /* draw again */
}

/* n bytes have arrived in buf, or 0 at the end of the file. */
static bool got(sw_io *io, void *state, ptrdiff_t n) {
    struct copy *c = state;

    if (n == 0)
        sw_task_done(io);
    else
        sw_io_write(io, c->to, c->buf, (size_t)n, written);
    return false;
}

static void close_files(void *state) {
    struct copy *c = state;
    if (c->from >= 0)
        close(c->from);
    if (c->to >= 0)
        close(c->to);
}

/* The task starts here. */
static bool start(sw_io *io, void *state) {
    struct copy *c = state;
    struct stat info;

    c->from = open("/proc/self/exe", O_RDONLY | O_CLOEXEC);
    c->to = open("/tmp", O_TMPFILE | O_WRONLY | O_CLOEXEC, 0600);
    sw_io_cleanup(io, close_files);
    if (c->from < 0 || c->to < 0 || fstat(c->from, &info) < 0) {
        sw_task_fail(io, "Couldn't open the files");
        return true;
    }
    c->size = info.st_size;
    read_next(io, c);
    return true;
}

static void draw(sw_ui *ui, void *data) {
    (void)data;
    sw_task *task = sw_task(ui, struct copy);
    const struct copy *c = task->state;
    char text[64];

    if (sw_btn(ui, "Copy"))
        sw_task_run(task, start, NULL);
    if (task->status == SW_TASK_ERROR) {
        sw_label(ui, task->error, sw_s.text.error);
    } else if (task->status != SW_TASK_IDLE) {
        snprintf(text, sizeof text, "%lld of %lld bytes", c->copied, c->size);
        sw_label(ui, text);
        sw_progress(ui, c->size ? 100.0f * c->copied / c->size : 0,
                    sw_s.w_full);
    }
}

int main(void) {
    return sw_run(
        &(sw_app){ .name = "copy", .width = 300, .height = 120, .draw = draw });
}
