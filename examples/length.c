/* Read a file a piece at a time and show its length. The file is this program,
 * which is always there and takes many reads. */
#include "swan.h"
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

struct panel {
    int length;
};

/* One run. The kernel writes into buf, so it lives here and not in the panel.
 */
struct load {
    struct panel *panel;
    int fd;
    char buf[4096];
};

static void close_file(void *state) {
    struct load *l = state;
    close(l->fd);
}

/* n bytes have arrived in buf, or 0 at the end of the file. */
static bool got(sw_io *io, void *state, ptrdiff_t n) {
    struct load *l = state;

    if (n < 0) {
        sw_task_fail(io, strerror((int)-n));
    } else if (n == 0) {
        sw_task_done(io);
    } else {
        l->panel->length += (int)n;
        sw_io_read(io, l->fd, l->buf, sizeof l->buf, got);
    }
    return true; /* draw again */
}

/* The task starts here. data is the panel. If it goes away, so does the run, so
 * got can use it too. */
static void load(sw_io *io, void *state, void *data) {
    struct load *l = state;

    l->panel = data;
    l->panel->length = 0;
    l->fd = open("/proc/self/exe", O_RDONLY);
    if (l->fd < 0) {
        sw_task_fail(io, "Couldn't open it");
        return;
    }
    sw_io_cleanup(io, close_file);
    sw_io_read(io, l->fd, l->buf, sizeof l->buf, got);
}

static void draw(sw_ui *ui, void *data) {
    (void)data;
    struct panel *p = sw_state(ui, struct panel);
    sw_task *task = sw_task(ui);
    char text[64];

    if (sw_btn(ui, "Load"))
        sw_task_run(task, struct load, load, p);
    if (task->status == SW_TASK_ERROR) {
        sw_label(ui, task->error, sw_s.text.error);
    } else if (task->status != SW_TASK_IDLE) {
        snprintf(text, sizeof text, "%d bytes", p->length);
        sw_label(ui, text);
    }
}

int main(void) {
    return sw_run(&(sw_app){
        .name = "length", .width = 300, .height = 100, .draw = draw });
}
