/* Count the lines of a file or a pipe as they come in:
 *
 *     journalctl -f | swan run reader
 *
 * A task reads a piece at a time with sw_io_stream, and draw shows what it has.
 */
#define _POSIX_C_SOURCE 200809L
#include "swan.h"
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

enum { LINES = 6, LINE = 80 };

/* One run. The kernel writes into buf, so it can't be a local variable. */
struct reader {
    const char *path; /* only until read_file returns */
    int fd, length;
    char line[LINE]; /* the one being read, until its end arrives */
    char buf[65536];
    /* For draw. */
    char last[LINES][LINE];
    long bytes, lines;
};

/* What is typed. */
struct field {
    char path[256];
};

static void close_file(void *data) {
    struct reader *r = data;

    if (r->fd > 0) /* not stdin */
        close(r->fd);
}

static void end_line(struct reader *r) {
    r->line[r->length] = 0;
    r->length = 0;
    snprintf(r->last[r->lines++ % LINES], LINE, "%s", r->line);
}

/* n bytes have arrived in buf, or 0 at the end. */
static bool got(sw_io *io, void *state, ptrdiff_t n) {
    struct reader *r = state;

    r->bytes += n;
    for (ptrdiff_t i = 0; i < n; i++) {
        if (r->buf[i] == '\n')
            end_line(r);
        else if (r->length < LINE - 1)
            r->line[r->length++] = r->buf[i] == '\t' ? ' ' : r->buf[i];
    }
    if (n == 0) {
        if (r->length) /* the last line had no end */
            end_line(r);
        sw_task_done(io);
    }
    return true;
}

/* The task starts here. */
static bool read_file(sw_io *io, void *state) {
    struct reader *r = state;
    const char *path = r->path;

    /* O_NONBLOCK, so that opening a named pipe doesn't wait for its writer. */
    r->fd =
        path[0] ? open(path, O_RDONLY | O_CLOEXEC | O_NONBLOCK) : STDIN_FILENO;
    if (r->fd < 0) {
        sw_task_fail(io, strerror(errno));
        return true;
    }
    sw_io_cleanup(io, close_file);
    sw_io_stream(io, r->fd, r->buf, sizeof r->buf, got);
    return true;
}

static void draw(sw_ui *ui, void *data) {
    static const char *const says[] = { "", "Reading", "Done", "",
                                        "Cancelled" };
    (void)data;
    struct field *field = sw_state(ui, struct field);
    sw_task *task = sw_task(ui, struct reader);
    const struct reader *r = task->state;
    char text[96];

    sw_div(ui, sw_s.flex_row, sw_s.items.center) {
        sw_input(ui, field->path, sizeof field->path, sw_s.grow(1),
                 sw_s.autofocus);
        if (task->status == SW_TASK_RUNNING) {
            if (sw_btn(ui, "Cancel"))
                sw_task_cancel(task);
        } else if (sw_btn(ui, "Read") || sw_input_submitted(ui)) {
            sw_task_run(task, read_file,
                        &(struct reader){ .path = field->path });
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
    snprintf(text, sizeof text, "%ld lines, %ld bytes", r->lines, r->bytes);
    sw_label(ui, text, sw_s.font.bold);
    for (long i = r->lines > LINES ? r->lines - LINES : 0; i < r->lines; i++)
        sw_label(ui, r->last[i % LINES], sw_s.text.xs, sw_s.truncate);
}

int main(void) {
    return sw_run(&(sw_app){
        .name = "reader",
        .width = 480,
        .height = 300,
        .draw = draw,
    });
}
