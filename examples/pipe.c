/* Read from a pipe as things arrive. A timer writes into the other end, in
 * place of another program, so the reads are real and only the source isn't. */
#include "swan.h"
#include <stdio.h>
#include <string.h>
#include <unistd.h>

enum { MESSAGES = 10 };

/* One run. */
struct run {
    int from, to; /* the two ends of the pipe */
    int sent;
    char buf[64];
};

struct panel {
    char text[64];
};

/* The other program: a message now and then, and in the end it hangs up. */
static bool send_next(sw_io *io, void *state) {
    struct run *r = state;
    char text[32];

    if (r->sent == MESSAGES) {
        close(r->to);
        r->to = -1;
        return false;
    }
    int length = snprintf(text, sizeof text, "Message %d", ++r->sent);
    if (write(r->to, text, (size_t)length) < 0 ||
        !sw_io_after(io, 400, send_next))
        sw_task_fail(io, "Couldn't send");
    return false;
}

/* Our side: n bytes have arrived in buf, or 0 when the other end is closed. */
static bool got(sw_io *io, void *state, ptrdiff_t n) {
    struct run *r = state;
    char text[64];

    if (n < 0) {
        sw_task_fail(io, strerror((int)-n));
    } else if (n == 0) {
        sw_task_done(io);
    } else {
        snprintf(text, sizeof text, "%.*s", (int)n, r->buf);
        sw_task_notify(io, text);
        if (!sw_io_read(io, r->from, r->buf, sizeof r->buf, got))
            sw_task_fail(io, "Couldn't read on");
    }
    return true;
}

static void updated(void *data, const void *event) {
    struct panel *p = data;
    snprintf(p->text, sizeof p->text, "%s", (const char *)event);
}

static void close_pipe(void *state) {
    struct run *r = state;
    close(r->from);
    if (r->to >= 0)
        close(r->to);
}

static void start(sw_task *task, struct panel *p) {
    sw_io *io = sw_task_start(task, struct run, updated, p);
    struct run *r = sw_io_state(io);
    int ends[2];

    if (pipe(ends) < 0) {
        sw_task_fail(io, "Couldn't make a pipe");
        return;
    }
    r->from = ends[0];
    r->to = ends[1];
    sw_io_cleanup(io, close_pipe);
    if (!sw_io_read(io, r->from, r->buf, sizeof r->buf, got) ||
        !sw_io_after(io, 400, send_next))
        sw_task_fail(io, "Couldn't start");
}

static void draw(sw_ui *ui, void *data) {
    static const char *const says[] = { "Nothing yet", "Waiting for more",
                                        "The other end is closed", "",
                                        "Cancelled" };
    (void)data;
    struct panel *p = sw_state(ui, struct panel);
    sw_task *task = sw_task(ui);

    if (task->status == SW_TASK_RUNNING) {
        if (sw_btn(ui, "Cancel"))
            sw_task_cancel(task);
    } else if (sw_btn(ui, "Start")) {
        p->text[0] = 0;
        start(task, p);
    }
    if (task->status == SW_TASK_ERROR)
        sw_label(ui, task->error, sw_s.text.error);
    else
        sw_label(ui, says[task->status], sw_s.text.muted);
    sw_label(ui, p->text);
}

int main(void) {
    return sw_run(&(sw_app){
        .name = "pipe",
        .width = 300,
        .height = 120,
        .draw = draw,
    });
}
