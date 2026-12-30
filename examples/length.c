/* Read a small file once and show its length: the shortest use of a task.
 * reader.c goes on to the end of a file of any size. */
#include "swan.h"
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

/* One run. The kernel writes into buf, so it lives here and not in the panel.
 */
struct load {
    int fd;
    char buf[4096];
};

struct panel {
    int length;
};

static void close_file(void *state) {
    close(((struct load *)state)->fd);
}

static bool got(sw_io *io, void *state, ptrdiff_t n) {
    (void)state;
    if (n < 0) {
        sw_task_fail(io, strerror((int)-n));
        return true;
    }
    int length = (int)n;
    sw_task_notify(io, &length);
    sw_task_done(io);
    return true;
}

static void updated(void *data, const void *event) {
    ((struct panel *)data)->length = *(const int *)event;
}

static void load(sw_task *task, struct panel *p) {
    sw_io *io = sw_task_start(task, struct load, updated, p);
    struct load *l = sw_io_state(io);

    l->fd = open("/etc/os-release", O_RDONLY);
    if (l->fd < 0) {
        sw_task_fail(io, "Couldn't open it");
        return;
    }
    sw_io_cleanup(io, close_file);
    if (!sw_io_read(io, l->fd, l->buf, sizeof l->buf, got))
        sw_task_fail(io, "Couldn't read it");
}

static void draw(sw_ui *ui, void *data) {
    (void)data;
    struct panel *p = sw_state(ui, struct panel);
    sw_task *task = sw_task(ui);
    char text[64];

    if (sw_btn(ui, "Load"))
        load(task, p);
    if (task->status == SW_TASK_ERROR) {
        sw_label(ui, task->error, sw_s.text.error);
    } else if (task->status == SW_TASK_DONE) {
        snprintf(text, sizeof text, "%d bytes", p->length);
        sw_label(ui, text);
    }
}

int main(void) {
    return sw_run(&(sw_app){
        .name = "length", .width = 300, .height = 100, .draw = draw });
}
