/* Count the lines of a file or a pipe as they come in:
 *
 *     journalctl -f | swan run reader
 *
 * A task reads a piece at a time with sw_io_read, and tells the window. */
#define _POSIX_C_SOURCE 200809L
#include "swan.h"
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

enum { LINES = 6, LINE = 80 };

/* One run. The kernel writes into buf, so it has to live here: the panel can
 * go away before the read does. */
struct reader {
    int fd, length;
    char line[LINE]; /* the last one, until its end arrives */
    char buf[4096];
};

struct update {
    long bytes;
    const char *line; /* a whole line, or NULL */
};

struct panel {
    char path[256];
    char last[LINES][LINE];
    long bytes, lines;
};

static void close_file(void *data) {
    struct reader *r = data;

    if (r->fd > 0) /* not stdin */
        close(r->fd);
}

static void updated(void *data, const void *event) {
    struct panel *p = data;
    const struct update *u = event;

    p->bytes += u->bytes;
    if (u->line) /* gone when we return, so copy it */
        snprintf(p->last[p->lines++ % LINES], LINE, "%s", u->line);
}

static void end_line(sw_io *io, struct reader *r) {
    r->line[r->length] = 0;
    r->length = 0;
    sw_task_notify(io, &(struct update){ .line = r->line });
}

static bool got(sw_io *io, void *data, ptrdiff_t n) {
    struct reader *r = data;

    if (n < 0) {
        sw_task_fail(io, strerror((int)-n));
        return true;
    }
    if (n == 0) {
        if (r->length)
            end_line(io, r);
        sw_task_done(io);
        return true;
    }
    for (ptrdiff_t i = 0; i < n; i++) {
        if (r->buf[i] == '\n')
            end_line(io, r);
        else if (r->length < LINE - 1)
            r->line[r->length++] = r->buf[i] == '\t' ? ' ' : r->buf[i];
    }
    sw_task_notify(io, &(struct update){ .bytes = n });
    if (!sw_io_read(io, r->fd, r->buf, sizeof r->buf, got))
        sw_task_fail(io, "Couldn't read on");
    return true;
}

static void read_file(sw_task *task, struct panel *p) {
    sw_io *io = sw_task_start(task, struct reader, updated, p);
    struct reader *r = sw_io_state(io);

    p->bytes = p->lines = 0;
    /* O_NONBLOCK, so that opening a named pipe doesn't wait for its writer. */
    r->fd = p->path[0] ? open(p->path, O_RDONLY | O_CLOEXEC | O_NONBLOCK)
                       : STDIN_FILENO;
    if (r->fd < 0) {
        sw_task_fail(io, strerror(errno));
        return;
    }
    sw_io_cleanup(io, close_file);
    if (!sw_io_read(io, r->fd, r->buf, sizeof r->buf, got))
        sw_task_fail(io, "Couldn't start reading");
}

static void draw(sw_ui *ui, void *data) {
    static const char *const says[] = { "", "Reading", "Done", "",
                                        "Cancelled" };
    (void)data;
    struct panel *p = sw_state(ui, struct panel);
    sw_task *task = sw_task(ui);
    char text[96];

    sw_div(ui, sw_s.flex_row, sw_s.items.center) {
        sw_input(ui, p->path, sizeof p->path, sw_s.grow(1), sw_s.autofocus);
        if (task->status == SW_TASK_RUNNING) {
            if (sw_btn(ui, "Cancel"))
                sw_task_cancel(task);
        } else if (sw_btn(ui, "Read") || sw_input_submitted(ui)) {
            read_file(task, p);
        }
    }
    if (task->status == SW_TASK_IDLE) {
        sw_label(ui, "A path, or nothing for what is piped in",
                 sw_s.text.muted);
        return;
    }
    if (task->status == SW_TASK_ERROR)
        sw_label(ui, task->error, sw_s.text.error);
    else
        sw_label(ui, says[task->status], sw_s.text.muted);
    snprintf(text, sizeof text, "%ld lines, %ld bytes", p->lines, p->bytes);
    sw_label(ui, text, sw_s.font.bold);
    for (long i = p->lines > LINES ? p->lines - LINES : 0; i < p->lines; i++)
        sw_label(ui, p->last[i % LINES], sw_s.text.xs, sw_s.truncate);
}

int main(void) {
    return sw_run(&(sw_app){
        .name = "reader",
        .width = 480,
        .height = 300,
        .draw = draw,
    });
}
