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

/* On another thread, with a copy of the struct. When it returns, draw gets what
 * is in there, and the task is done. */
static void find_factor(sw_thread *thread, void *state) {
    struct job *job = state;
    unsigned long long n = job->number, i = 3;
    double root = sqrt((double)n);

    if (n < 2) {
        sw_thread_fail(thread, "Type a number from 2 up");
        return;
    }
    if (n % 2 == 0)
        i = 2;
    for (; n % i && i <= n / i; i += 2) {
        if (i % 65536 != 1)
            continue;
        if (sw_thread_cancelled(thread))
            return;
        int percent = (int)(100 * (double)i / root);
        if (percent > job->percent) {
            job->percent = percent;
            sw_thread_show(thread); /* draw gets it as it is now */
        }
    }
    job->factor = n % i ? n : i;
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
            unsigned long long number = strtoull(field->text, NULL, 10);
            sw_task_run_thread(task, find_factor,
                               &(struct job){ .number = number });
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
