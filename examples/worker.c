/* Find the smallest factor of a number on another thread. It stands in for a
 * call that takes seconds and can't be divided, such as one in a library. */
#include "swan.h"
#include <stdio.h>
#include <stdlib.h>

struct job {
    unsigned long long number, factor;
};

struct panel {
    char text[20];
    struct job last;
};

static void find_factor(sw_work *work, void *data) {
    struct job *job = data;
    unsigned long long n = job->number, i = 3;

    if (n % 2 == 0)
        i = 2;
    for (; n % i && i <= n / i; i += 2)
        if (i % 65536 == 1 && sw_work_cancelled(work))
            return;
    job->factor = n % i ? n : i;
}

static bool found(sw_io *io, void *state, void *data) {
    (void)state;
    sw_task_notify(io, data);
    sw_task_done(io);
    return true;
}

static void updated(void *data, const void *event) {
    ((struct panel *)data)->last = *(const struct job *)event;
}

static void draw(sw_ui *ui, void *data) {
    (void)data;
    struct panel *p = sw_state(ui, struct panel);
    sw_task *task = sw_task(ui);
    char text[96];

    sw_input(ui, p->text, sizeof p->text, sw_s.w_full, sw_s.autofocus);
    if (sw_input_submitted(ui) && strtoull(p->text, NULL, 10) > 1) {
        sw_io *io = sw_task_start(task, struct job, updated, p);
        struct job *job = sw_io_state(io);
        job->number = strtoull(p->text, NULL, 10);
        if (!sw_io_work(io, find_factor, job, found))
            sw_task_fail(io, "Couldn't start a thread");
    }
    if (task->status == SW_TASK_RUNNING) {
        sw_div(ui, sw_s.flex_row, sw_s.items.center) {
            sw_label(ui, "Working...");
            if (sw_btn(ui, "Cancel", sw_s.sm))
                sw_task_cancel(task);
        }
    } else if (task->status == SW_TASK_ERROR) {
        sw_label(ui, task->error, sw_s.text.error);
    } else if (p->last.number) {
        snprintf(text, sizeof text, "%llu: smallest factor %llu",
                 p->last.number, p->last.factor);
        sw_label(ui, text);
    } else {
        sw_label(ui, "Type 1000000000000000003 and press Enter",
                 sw_s.text.muted);
    }
}

int main(void) {
    return sw_run(&(sw_app){
        .name = "worker",
        .width = 400,
        .height = 100,
        .draw = draw,
    });
}
