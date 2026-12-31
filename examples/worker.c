/* Find the smallest factor of a number on another thread, which says how far it
 * is. It stands in for any function that takes seconds. */
#include "swan.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

/* One run. */
struct job {
    unsigned long long number, factor;
    int percent;
};

/* What is typed. */
struct field {
    char text[20];
};

/* On another thread. It sends how far it is, and leaves the answer in job. */
static void find_factor(sw_work *work, void *data) {
    struct job *job = data;
    unsigned long long n = job->number, i = 3;
    double root = sqrt((double)n);
    int sent = 0;

    if (n % 2 == 0)
        i = 2;
    for (; n % i && i <= n / i; i += 2) {
        if (i % 65536 != 1)
            continue;
        if (sw_work_cancelled(work))
            return;
        int percent = (int)(100 * (double)i / root);
        if (percent > sent) {
            sent = percent;
            sw_work_notify(work, &sent);
        }
    }
    job->factor = n % i ? n : i;
}

/* Back on the window's thread, at each percent. */
static void updated(void *state, const void *event) {
    struct job *job = state;
    job->percent = *(const int *)event;
}

/* And when find_factor has returned. */
static bool found(sw_io *io, void *state, void *data) {
    (void)state;
    (void)data;
    sw_task_done(io);
    return true;
}

/* The task starts here. data is the text with the number. */
static void start(sw_io *io, void *state, void *data) {
    struct job *job = state;

    job->number = strtoull(data, NULL, 10);
    if (job->number < 2) {
        sw_task_fail(io, "Type a number from 2 up");
        return;
    }
    sw_task_on_notify(io, updated);
    sw_io_work(io, find_factor, job, found);
}

static void draw(sw_ui *ui, void *data) {
    struct field *field = data;
    sw_task *task = sw_task(ui, struct job);
    const struct job *job = task->state;
    char text[96];

    sw_div(ui, sw_s.flex_row, sw_s.items.center) {
        sw_input(ui, field->text, sizeof field->text, sw_s.grow(1),
                 sw_s.autofocus);
        if (task->status == SW_TASK_RUNNING) {
            if (sw_btn(ui, "Cancel"))
                sw_task_cancel(task);
        } else if (sw_btn(ui, "Start") || sw_input_submitted(ui)) {
            sw_task_run(task, start, field->text);
        }
    }
    if (task->status == SW_TASK_RUNNING) {
        sw_progress(ui, (float)job->percent, sw_s.w_full);
    } else if (task->status == SW_TASK_ERROR) {
        sw_label(ui, task->error, sw_s.text.error);
    } else if (task->status == SW_TASK_CANCELLED) {
        sw_label(ui, "Cancelled", sw_s.text.muted);
    } else if (task->status == SW_TASK_DONE) {
        snprintf(text, sizeof text, "%llu: smallest factor %llu", job->number,
                 job->factor);
        sw_label(ui, text);
    } else {
        sw_label(ui, "Finds the smallest factor of a number", sw_s.text.muted);
    }
}

int main(void) {
    /* A prime, so there is no factor to find early: about 10 seconds. */
    struct field field = { .text = "4000000000000000037" };

    return sw_run(&(sw_app){
        .name = "worker",
        .width = 480,
        .height = 100,
        .state = &field,
        .draw = draw,
    });
}
