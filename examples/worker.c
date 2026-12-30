/* Find the smallest factor of a number on another thread, which says how far it
 * is. It stands in for any function that takes seconds. */
#include "swan.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

struct job {
    unsigned long long number, factor;
    int percent;
};

struct panel {
    char text[20];
    struct job last;
};

static void find_factor(sw_work *work, void *data) {
    struct job *job = data;
    unsigned long long n = job->number, i = 3;
    double root = sqrt((double)n);

    if (n % 2 == 0)
        i = 2;
    for (; n % i && i <= n / i; i += 2) {
        if (i % 65536 != 1)
            continue;
        if (sw_work_cancelled(work))
            return;
        int percent = (int)(100 * (double)i / root);
        if (percent > job->percent) {
            job->percent = percent;
            sw_work_notify(work, job);
        }
    }
    job->factor = n % i ? n : i;
}

static bool found(sw_io *io, void *state, void *data) {
    (void)state;
    sw_task_notify(io, data);
    sw_task_done(io);
    return true;
}

/* Hears from both: how far it is, and the answer. */
static void updated(void *data, const void *event) {
    ((struct panel *)data)->last = *(const struct job *)event;
}

static void start(sw_task *task, struct panel *p) {
    unsigned long long number = strtoull(p->text, NULL, 10);

    if (number < 2)
        return;
    p->last = (struct job){ .number = number };
    sw_io *io = sw_task_start(task, struct job, updated, p);
    struct job *job = sw_io_state(io);
    job->number = number;
    if (!sw_io_work(io, find_factor, job, found))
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
