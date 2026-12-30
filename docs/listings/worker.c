/* Find the smallest factor of a number on another thread. It stands in for a
 * call that takes seconds and can't be divided, such as one in a library. */
#define _POSIX_C_SOURCE 200809L
#include "swan.h"
#include <pthread.h>
#include <sched.h>
#include <semaphore.h>
#include <stdio.h>
#include <stdlib.h>

struct job {
    int id; /* 0 to stop */
    unsigned long long number;
};
struct answer {
    int id;
    unsigned long long number, factor;
};
struct app {
    sw_channel *jobs, *answers;
    sem_t waiting; /* wakes the worker */
    pthread_t thread;
    char text[20];
    int asked; /* the id of the newest job */
    struct answer last;
};

static unsigned long long smallest_factor(unsigned long long n) {
    if (n % 2 == 0)
        return 2;
    for (unsigned long long i = 3; i <= n / i; i += 2)
        if (n % i == 0)
            return i;
    return n;
}

static void *worker(void *data) {
    struct app *a = data;
    struct job job;

    for (;;) {
        sem_wait(&a->waiting);
        if (!sw_channel_receive(a->jobs, &job))
            continue; /* taken together with an earlier one */
        while (sw_channel_receive(a->jobs, &job)) {
            /* Only the newest matters. */
        }
        if (!job.id)
            return NULL;
        struct answer answer = { job.id, job.number,
                                 smallest_factor(job.number) };
        sw_channel_send(a->answers, &answer);
    }
}

static bool send_job(struct app *a, struct job job) {
    return sw_channel_send(a->jobs, &job) && sem_post(&a->waiting) == 0;
}

static bool answered(sw_io *io, void *data, const void *message) {
    struct app *a = data;
    const struct answer *answer = message;
    (void)io;
    if (answer->id != a->asked)
        return false; /* to a question that was replaced or cancelled */
    a->last = *answer;
    return true;
}

static void start(sw_io *io, void *data) {
    struct app *a = data;
    if (!sw_io_listen(io, a->answers, answered) ||
        pthread_create(&a->thread, NULL, worker, a) != 0) {
        fprintf(stderr, "worker: can't start\n");
        exit(1);
    }
}

static void draw(sw_ui *ui, void *data) {
    struct app *a = data;
    char text[96];

    sw_input(ui, a->text, sizeof a->text, sw_s.w_full, sw_s.autofocus);
    if (sw_input_submitted(ui)) {
        unsigned long long number = strtoull(a->text, NULL, 10);
        if (number > 1 && send_job(a, (struct job){ a->asked + 1, number }))
            a->asked++;
    }
    if (a->last.id != a->asked) {
        sw_div(ui, sw_s.flex_row, sw_s.items.center) {
            sw_label(ui, "Working...");
            if (sw_btn(ui, "Cancel", sw_s.sm))
                a->last.id = ++a->asked; /* no answer will have this id */
        }
    } else if (a->last.number) {
        snprintf(text, sizeof text, "%llu: smallest factor %llu",
                 a->last.number, a->last.factor);
        sw_label(ui, text);
    }
}

int main(void) {
    struct app app = {
        .jobs = sw_channel_new(struct job, 8),
        .answers = sw_channel_new(struct answer, 8),
    };
    if (!app.jobs || !app.answers || sem_init(&app.waiting, 0, 0) != 0)
        return 1;
    int status = sw_run(&(sw_app){
        .name = "worker",
        .width = 400,
        .height = 100,
        .state = &app,
        .draw = draw,
        .start = start,
    });
    if (!app.thread)
        return status; /* there was no window */
    /* This waits for the job that is going on, if any. */
    while (!send_job(&app, (struct job){ 0 }))
        sched_yield();
    pthread_join(app.thread, NULL);
    sem_destroy(&app.waiting);
    sw_channel_free(app.jobs);
    sw_channel_free(app.answers);
    return status;
}
