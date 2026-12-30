/* Find the smallest factor of a number on another thread. It stands in for a
 * call that takes seconds and can't be divided, such as one in a library. */
#include "swan.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

/* What the thread tells the window. */
struct report {
    unsigned long long number, factor;
    int percent;
};

struct job {
    struct report report;
    sw_channel *reports;
};

struct panel {
    char text[20];
    struct report last;
};

static void find_factor(sw_work *work, void *data) {
    struct job *job = data;
    struct report *r = &job->report;
    unsigned long long n = r->number, i = 3;
    double root = sqrt((double)n);

    if (n % 2 == 0)
        i = 2;
    for (; n % i && i <= n / i; i += 2) {
        if (i % 65536 != 1)
            continue;
        if (sw_work_cancelled(work))
            return;
        int percent = (int)(100 * (double)i / root);
        if (percent > r->percent) {
            r->percent = percent;
            sw_channel_send(job->reports, r);
        }
    }
    r->factor = n % i ? n : i;
}

static bool progressed(sw_io *io, void *state, const void *message) {
    (void)state;
    sw_task_notify(io, message);
    return true;
}

static bool found(sw_io *io, void *state, void *data) {
    (void)data;
    sw_task_notify(io, &((struct job *)state)->report);
    sw_task_done(io);
    return true;
}

static void updated(void *data, const void *event) {
    ((struct panel *)data)->last = *(const struct report *)event;
}

static void free_reports(void *state) {
    sw_channel_free(((struct job *)state)->reports);
}

static void start(sw_task *task, struct panel *p) {
    unsigned long long number = strtoull(p->text, NULL, 10);

    if (number < 2)
        return;
    p->last = (struct report){ .number = number };
    sw_io *io = sw_task_start(task, struct job, updated, p);
    struct job *job = sw_io_state(io);
    job->report.number = number;
    job->reports = sw_channel_new(struct report, 16);
    sw_io_cleanup(io, free_reports);
    if (!job->reports || !sw_io_listen(io, job->reports, progressed) ||
        !sw_io_work(io, find_factor, job, found))
        sw_task_fail(io, "Couldn't start a thread");
}

static void draw(sw_ui *ui, void *data) {
    struct panel *p = data;
    sw_task *task = sw_task(ui);
    char text[96];

    sw_div(ui, sw_s.flex_row, sw_s.items.center) {
        sw_input(ui, p->text, sizeof p->text, sw_s.grow(1), sw_s.autofocus);
        if (task->status == SW_TASK_RUNNING) {
            if (sw_btn(ui, "Cancel"))
                sw_task_cancel(task);
        } else if (sw_btn(ui, "Start") || sw_input_submitted(ui)) {
            start(task, p);
        }
    }
    if (task->status == SW_TASK_RUNNING) {
        sw_progress(ui, (float)p->last.percent, sw_s.w_full);
    } else if (task->status == SW_TASK_ERROR) {
        sw_label(ui, task->error, sw_s.text.error);
    } else if (task->status == SW_TASK_CANCELLED) {
        sw_label(ui, "Cancelled", sw_s.text.muted);
    } else if (task->status == SW_TASK_DONE) {
        snprintf(text, sizeof text, "%llu: smallest factor %llu",
                 p->last.number, p->last.factor);
        sw_label(ui, text);
    } else {
        sw_label(ui, "Finds the smallest factor of a number", sw_s.text.muted);
    }
}

int main(void) {
    /* A prime, so there is no factor to find early: about 10 seconds. */
    struct panel panel = { .text = "4000000000000000037" };

    return sw_run(&(sw_app){
        .name = "worker",
        .width = 480,
        .height = 100,
        .state = &panel,
        .draw = draw,
    });
}
