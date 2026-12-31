/* Tasks: their status, what they tell the component, and what is left when the
 * component, the run or the whole loop goes away first. Reads are from pipes,
 * on a real ring. Without io_uring only the parts with timers are tested. */
#define _GNU_SOURCE
#include "io.h"
#include "ui.h"
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

enum { W = 64, H = 64, ITEMS = 3 };

/* What a component remembers, and what the test sees of it. */
struct panel {
    int events, total;
    char last[32];
};

/* The state of every task here. Each kind of run uses its own part, and most
 * tell a panel, which goes away with its task. */
struct run {
    _Alignas(max_align_t) char part[128];
    struct panel *panel;
};

struct seen {
    const struct run *state;
    struct panel *panel;
    sw_task *task;
    sw_task_status status;
    char error[64];
    int events, total;
};

struct app {
    bool hide[ITEMS], no_panel[ITEMS], no_task[ITEMS], reverse;
    struct seen seen[ITEMS];
    /* Done in draw, for the item it is for, once. */
    void (*act)(sw_task *task, struct panel *p);
    int item;
    int app_events;
};

static struct io_loop loop;
static struct app app;
static sw_io root;
static sw_ui ui;
static uint32_t pixels[W * H];
static int display[2];
static bool ring;
static int cleaned, stale;

static void draw(sw_ui *u, void *data) {
    struct app *a = data;

    for (int n = 0; n < ITEMS; n++) {
        int i = a->reverse ? ITEMS - 1 - n : n;
        if (a->hide[i])
            continue;
        sw_key(u, i) {
            struct panel *p = a->no_panel[i] ? NULL : sw_state(u, struct panel);
            sw_task *task = a->no_task[i] ? NULL : sw_task(u, struct run);
            if (a->act && a->item == i) {
                a->act(task, p);
                a->act = NULL;
            }
            struct seen *s = &a->seen[i];
            *s = (struct seen){ .panel = p, .task = task };
            if (task)
                s->state = task->state;
            if (task) {
                s->status = task->status;
                snprintf(s->error, sizeof s->error, "%s",
                         task->error ? task->error : "");
                assert((task->error != NULL) ==
                       (task->status == SW_TASK_ERROR));
            }
            if (p) {
                s->events = p->events;
                s->total = p->total;
            }
            sw_space(u, 4, 4);
        }
    }
}

static const sw_app the_app = {
    .draw = draw, .state = &app, .width = W, .height = H
};

static void frame(void) {
    ui_render(&ui, pixels, W, H);
}

static void act(int item, void (*fn)(sw_task *, struct panel *)) {
    app.item = item;
    app.act = fn;
    frame();
    assert(!app.act);
}

/* One turn, waiting up to ms. True if it asked for a frame. */
static bool turn(int ms) {
    bool ready;

    if (ring)
        assert(io_wait(&loop, display[0], ms, &ready) == 0);
    return io_dispatch(&loop);
}

/* Until every run has let go of its memory. */
static void drain(void) {
    int64_t end = io_now() + 5000;

    while (loop.scopes && io_now() < end)
        turn(100);
    assert(!loop.scopes && !loop.ops);
}

static void open_all(void) {
    app = (struct app){ 0 };
    cleaned = stale = 0;
    root = (sw_io){ .loop = &loop, .state = &app };
    if (ring)
        assert(io_loop_open(&loop) == 0);
    assert(ui_init(&ui, &the_app));
    ui.width = W;
    ui.height = H;
    ui.app_io = &root;
    frame();
}

static void close_all(void) {
    io_loop_close(&loop);
    ui_free(&ui);
}

static void updated(void *state, const void *event) {
    struct panel *p = ((struct run *)state)->panel;

    p->events++;
    p->total += *(const int *)event;
}

/* Counting work. */

struct count {
    int next, end;
    const char *fail;
    bool quiet; /* tell nobody, and return false */
};

static void count_cleanup(void *data) {
    assert(data);
    cleaned++;
}

static bool count_next(sw_io *io, void *data) {
    struct count *c = data;

    if (c->next == c->end) {
        if (c->fail) {
            char message[64]; /* gone when we return */
            snprintf(message, sizeof message, "%s at %d", c->fail, c->next);
            sw_task_fail(io, message);
            sw_task_fail(io, "again");
            memset(message, 'x', sizeof message - 1);
        } else {
            sw_task_done(io);
        }
        /* It is over: none of these do anything. */
        sw_task_done(io);
        sw_task_notify(io, &c->end);
        assert(!sw_io_defer(io, count_next) && !sw_io_after(io, 1, count_next));
        return false;
    }
    c->next++;
    if (!c->quiet)
        sw_task_notify(io, &c->next);
    assert(sw_io_defer(io, count_next));
    return false;
}

/* What the next run of count_begin gets. */
static struct count setup;
static sw_notify_fn listener;

static void count_begin(sw_io *io, void *state, void *data) {
    struct count *c = state;

    ((struct run *)state)->panel = data;
    assert(sw_io_state(io) == state);
    assert(!c->next && !c->end && !c->fail && !c->quiet);
    assert((uintptr_t)c % _Alignof(max_align_t) == 0);
    *c = setup;
    if (listener)
        sw_task_on_notify(io, listener);
    sw_io_cleanup(io, count_cleanup);
    assert(sw_io_defer(io, count_next));
}

static void count_run(sw_task *task, sw_notify_fn notify, void *data,
                      struct count count) {
    setup = count;
    listener = notify;
    sw_task_run(task, count_begin, data);
    assert(task->status == SW_TASK_RUNNING && !task->error);
}

static void count_3(sw_task *task, struct panel *p) {
    count_run(task, updated, p, (struct count){ .end = 3 });
}

static void count_forever(sw_task *task, struct panel *p) {
    count_run(task, updated, p, (struct count){ .end = 1 << 30 });
}

static void count_quietly(sw_task *task, struct panel *p) {
    count_run(task, updated, p, (struct count){ .end = 3, .quiet = true });
}

static void count_and_fail(sw_task *task, struct panel *p) {
    count_run(task, updated, p, (struct count){ .end = 2, .fail = "stopped" });
}

static void to_nobody(sw_task *task, struct panel *p) {
    (void)p;
    count_run(task, NULL, NULL, (struct count){ .end = 2, .quiet = true });
}

static void app_updated(void *state, const void *event) {
    (void)event;
    (void)state;
    app.app_events++;
}

static void to_app(sw_task *task, struct panel *p) {
    (void)p;
    count_run(task, app_updated, NULL, (struct count){ .end = 1 << 30 });
}

static void begin_failed(sw_io *io, void *state, void *data) {
    (void)state;
    (void)data;
    sw_task_fail(io, "no room");
    assert(!sw_io_defer(io, count_next));
}

static void fail_at_once(sw_task *task, struct panel *p) {
    sw_task_run(task, begin_failed, p);
    assert(task->status == SW_TASK_ERROR && !strcmp(task->error, "no room"));
}

static void cancel(sw_task *task, struct panel *p) {
    (void)p;
    sw_task_cancel(task);
}

static void reset(sw_task *task, struct panel *p) {
    (void)p;
    sw_task_reset(task);
    assert(task->status == SW_TASK_IDLE && !task->error);
}

static void test_status(void) {
    open_all();
    struct seen *s = &app.seen[0];

    assert(s->status == SW_TASK_IDLE && !loop.redraw);
    act(0, cancel);
    act(0, reset);
    assert(s->status == SW_TASK_IDLE && !loop.redraw);

    act(0, count_3);
    assert(s->status == SW_TASK_RUNNING && loop.redraw);
    int turns = 0;
    while (turn(100) && turns < 50) {
        frame();
        turns++;
    }
    assert(turns >= 4 && s->status == SW_TASK_DONE);
    assert(s->events == 3 && s->total == 1 + 2 + 3);
    assert(cleaned == 1 && !loop.scopes && !loop.ops);
    /* Nothing else moved, and finished work isn't cancelled. */
    assert(app.seen[1].status == SW_TASK_IDLE && !app.seen[1].events);
    act(0, cancel);
    assert(s->status == SW_TASK_DONE);
    act(0, reset);
    assert(s->status == SW_TASK_IDLE && s->events == 3);

    act(0, count_and_fail);
    drain();
    frame();
    assert(s->status == SW_TASK_ERROR && !strcmp(s->error, "stopped at 2"));
    assert(cleaned == 2);
    act(0, count_3); /* which forgets the error */
    drain();
    frame();
    assert(s->status == SW_TASK_DONE && cleaned == 3);

    act(0, fail_at_once);
    assert(s->status == SW_TASK_ERROR && !strcmp(s->error, "no room"));
    drain();
    act(0, reset);
    act(0, to_nobody);
    drain();
    frame();
    assert(s->status == SW_TASK_DONE);

    /* Callbacks that return false and tell nobody don't cause frames, but the
     * end of the run does. */
    act(0, count_quietly);
    turn(0);
    int frames = 0;
    for (int i = 0; i < 6; i++)
        frames += turn(0);
    frame();
    assert(frames == 1 && s->status == SW_TASK_DONE);
    close_all();
}

static void test_cancel(void) {
    open_all();
    struct seen *s = &app.seen[0];

    act(0, count_forever);
    turn(0);
    turn(0);
    act(0, cancel);
    int events = s->events;
    assert(events >= 2 && s->status == SW_TASK_CANCELLED && loop.redraw);
    drain();
    frame();
    /* What it found stays. */
    assert(s->events == events && s->status == SW_TASK_CANCELLED);
    act(0, count_forever);
    turn(0);
    act(0, reset);
    drain();
    frame();
    assert(s->status == SW_TASK_IDLE && cleaned == 2);

    /* Started again in one frame, twice. */
    act(0, count_forever);
    act(0, count_forever);
    act(0, count_3);
    drain();
    frame();
    assert(s->status == SW_TASK_DONE && cleaned == 5);
    close_all();
}

/* Receivers that end the run they hear from. */
static sw_task *own;

static void cancel_updated(void *state, const void *event) {
    updated(state, event);
    if (((struct run *)state)->panel->events == 2)
        sw_task_cancel(own);
}

static void replace_updated(void *state, const void *event) {
    struct panel *p = ((struct run *)state)->panel;

    updated(state, event);
    if (p->events == 2) {
        assert(!cleaned);
        count_run(own, updated, p, (struct count){ .end = 3 });
        assert(!cleaned); /* our caller still uses its state */
    }
}

/* Unlike count_next, notes how the run was when notify returned. */
static bool ended_next(sw_io *io, void *data) {
    struct count *c = data;

    c->next++;
    sw_task_notify(io, &c->next);
    if (c->next == 2) {
        assert(!sw_io_defer(io, ended_next));
        sw_task_fail(io, "too late");
        sw_task_notify(io, &c->next);
        c->next = 0;
        return false;
    }
    assert(sw_io_defer(io, ended_next));
    return false;
}

static void begin_ended(sw_io *io, void *state, void *data) {
    ((struct run *)state)->panel = data;
    sw_task_on_notify(io, listener);
    sw_io_cleanup(io, count_cleanup);
    assert(sw_io_defer(io, ended_next));
}

static void start_ended(sw_task *task, sw_notify_fn notify, struct panel *p) {
    own = task;
    listener = notify;
    sw_task_run(task, begin_ended, p);
}

static void cancel_inside(sw_task *task, struct panel *p) {
    start_ended(task, cancel_updated, p);
}

static void replace_inside(sw_task *task, struct panel *p) {
    start_ended(task, replace_updated, p);
}

static void test_notify(void) {
    open_all();
    struct seen *s = &app.seen[0];

    act(0, cancel_inside);
    drain();
    frame();
    assert(s->status == SW_TASK_CANCELLED && s->events == 2 && cleaned == 1);
    close_all();

    open_all();
    act(0, replace_inside);
    drain();
    frame();
    assert(s->status == SW_TASK_DONE && s->events == 2 + 3 && cleaned == 2);
    close_all();
}

/* Runs that nothing would ever call again. */

static bool forgets(sw_io *io, void *data) {
    (void)io;
    (void)data;
    return false;
}

static void begin_nothing(sw_io *io, void *state, void *data) {
    (void)state;
    (void)data;
    sw_io_cleanup(io, count_cleanup);
}

static void begin_forgetful(sw_io *io, void *state, void *data) {
    begin_nothing(io, state, data);
    assert(sw_io_defer(io, forgets) && sw_io_after(io, 1, forgets));
}

static void run_nothing(sw_task *task, struct panel *p) {
    sw_task_run(task, begin_nothing, p);
    assert(task->status == SW_TASK_ERROR);
}

static void run_forgetful(sw_task *task, struct panel *p) {
    sw_task_run(task, begin_forgetful, p);
}

/* The function that starts the work can notify, and end or replace its run. */
static void begin_done(sw_io *io, void *state, void *data) {
    ((struct run *)state)->panel = data;
    sw_task_on_notify(io, updated);
    sw_task_notify(io, &(int){ 7 });
    begin_nothing(io, state, data);
    sw_task_done(io);
}

static void run_done(sw_task *task, struct panel *p) {
    sw_task_run(task, begin_done, p);
    assert(task->status == SW_TASK_DONE && p->total == 7 && !cleaned);
}

static void begin_replaced(sw_io *io, void *state, void *data) {
    begin_nothing(io, state, data);
    count_run(own, updated, data, (struct count){ .end = 3 });
    assert(!cleaned && !((struct count *)state)->next);
    sw_task_done(io); /* of the old run, so nothing */
}

static void run_replaced(sw_task *task, struct panel *p) {
    own = task;
    sw_task_run(task, begin_replaced, p);
    assert(task->status == SW_TASK_RUNNING);
}

static void test_begin(void) {
    open_all();
    struct seen *s = &app.seen[0];

    act(0, run_done);
    drain();
    assert(cleaned == 1);
    act(0, reset);
    cleaned = 0;
    act(0, run_replaced);
    drain();
    frame();
    assert(s->status == SW_TASK_DONE && s->events == 1 + 3 && cleaned == 2);

    /* Both print why. */
    fflush(stderr);
    int err = dup(STDERR_FILENO), null = open("/dev/null", O_WRONLY);
    dup2(null, STDERR_FILENO);
    act(0, run_nothing);
    assert(s->status == SW_TASK_ERROR && loop.redraw);
    drain();
    assert(cleaned == 3);
    /* Not while the timer is still to come. */
    act(0, run_forgetful);
    app.seen[0].status = SW_TASK_IDLE;
    frame();
    assert(s->status == SW_TASK_RUNNING);
    int64_t end = io_now() + 5000;
    while (loop.scopes && io_now() < end) {
        if (turn(5))
            frame();
        assert(!loop.ops || s->status == SW_TASK_RUNNING);
    }
    dup2(err, STDERR_FILENO);
    close(err);
    close(null);
    assert(s->status == SW_TASK_ERROR && s->error[0] && cleaned == 4);
    close_all();
}

/* What draw can see of a run. */

struct value {
    int number;
};

static int value_of(const sw_task *task) {
    return ((const struct value *)task->state)->number;
}

static bool value_next(sw_io *io, void *state) {
    if (++((struct value *)state)->number == 12)
        sw_task_done(io);
    else
        assert(sw_io_defer(io, value_next));
    return true;
}

static void begin_value(sw_io *io, void *state, void *data) {
    struct value *v = state;

    assert(!v->number);
    v->number = *(const int *)data;
    sw_io_cleanup(io, count_cleanup);
    assert(sw_io_defer(io, value_next));
}

static void run_value(sw_task *task, struct panel *p) {
    int input = 10; /* on the stack, as only begin_value needs it */

    (void)p;
    sw_task_run(task, begin_value, &input);
    assert(value_of(task) == 10);
}

/* The state of the frame's start can be read until its end. */
static void run_twice(sw_task *task, struct panel *p) {
    const struct value *before = task->state;
    int number = before->number;

    run_value(task, p);
    const struct value *first = task->state;
    assert(first != before && before->number == number);
    run_value(task, p);
    assert(task->state != first && first->number == 10);
    sw_task_reset(task);
    assert(!value_of(task) && first->number == 10 && before->number == number);
    run_value(task, p);
    assert(before->number == number);
}

static void test_state(void) {
    open_all();
    struct seen *s = &app.seen[0];

    assert(s->state && !value_of(s->task));
    act(0, run_value);
    assert(value_of(s->task) == 10);
    turn(0);
    frame();
    assert(value_of(s->task) == 11);
    drain();
    frame();
    /* It stays when the run is over and cleaned up. */
    assert(s->status == SW_TASK_DONE && cleaned == 1);
    assert(value_of(s->task) == 12);
    act(0, run_twice);
    assert(value_of(s->task) == 10);
    turn(0);
    act(0, cancel);
    drain();
    frame();
    assert(s->status == SW_TASK_CANCELLED && value_of(s->task) == 11);
    assert(cleaned == 4);
    act(0, reset);
    assert(s->status == SW_TASK_IDLE && !value_of(s->task));
    act(0, run_value);
    close_all();
    assert(cleaned == 5);
}

static void test_removal(void) {
    open_all();

    /* The whole component. */
    act(1, count_forever);
    turn(0);
    app.hide[1] = true;
    frame();
    assert(ui.tasks && loop.redraw);
    drain();
    assert(cleaned == 1);
    app.hide[1] = false;
    frame();
    assert(app.seen[1].status == SW_TASK_IDLE && !app.seen[1].events);

    /* Only the task. */
    act(1, count_forever);
    turn(0);
    app.no_task[1] = true;
    frame();
    drain();
    frame();
    int events = app.seen[1].events;
    assert(cleaned == 2 && events >= 1);
    app.no_task[1] = false;
    frame();
    assert(app.seen[1].status == SW_TASK_IDLE);

    /* Both move with their key, and an app's state can't go away. */
    act(0, count_forever);
    struct panel *p = app.seen[0].panel;
    app.reverse = true;
    frame();
    turn(0);
    frame();
    assert(app.seen[0].panel == p && app.seen[0].status == SW_TASK_RUNNING);
    assert(app.seen[0].events && !app.seen[2].events);
    app.hide[0] = true;
    frame();
    drain();
    act(2, to_app);
    turn(0);
    app.no_panel[2] = true;
    frame();
    turn(0);
    assert(app.app_events >= 2 && loop.scopes);

    /* A window that closes with work going on. */
    close_all();
    assert(cleaned == 4);
}

/* Reading. */

struct reader {
    int fd;
    char buf[16];
};

static int next_fd;

static void reader_cleanup(void *data) {
    struct reader *r = data;

    assert(close(r->fd) == 0);
    cleaned++;
}

static bool reader_got(sw_io *io, void *data, ptrdiff_t n) {
    struct reader *r = data;

    if (n <= 0) {
        if (n)
            sw_task_fail(io, strerror((int)-n));
        else
            sw_task_done(io);
        return false;
    }
    int count = (int)n;
    sw_task_notify(io, &count);
    if (!sw_io_read(io, r->fd, r->buf, sizeof r->buf, reader_got))
        stale++; /* the notification ended it */
    return false;
}

static void begin_read(sw_io *io, void *state, void *data) {
    struct reader *r = state;

    ((struct run *)state)->panel = data;
    sw_task_on_notify(io, updated);
    r->fd = next_fd;
    sw_io_cleanup(io, reader_cleanup);
    assert(sw_io_read(io, r->fd, r->buf, sizeof r->buf, reader_got));
}

static void read_fd(sw_task *task, struct panel *p) {
    sw_task_run(task, begin_read, p);
}

/* Returns the end to write to. */
static int new_pipe(void) {
    int fds[2];

    assert(pipe2(fds, O_CLOEXEC) == 0);
    next_fd = fds[0];
    return fds[1];
}

static void await(int item, int total) {
    int64_t end = io_now() + 5000;

    while (app.seen[item].total < total && io_now() < end) {
        turn(100);
        frame();
    }
    assert(app.seen[item].total == total);
}

static void test_reads(void) {
    open_all();
    struct seen *s = &app.seen[0];

    /* In pieces, then the end. */
    int a = new_pipe();
    act(0, read_fd);
    assert(write(a, "one", 3) == 3);
    await(0, 3);
    assert(write(a, "a good deal more than 16", 24) == 24);
    await(0, 27);
    assert(s->events >= 3 && s->status == SW_TASK_RUNNING);
    close(a);
    drain();
    frame();
    assert(s->status == SW_TASK_DONE && cleaned == 1);

    /* B replaces A while A's read is with the kernel. */
    a = new_pipe();
    act(0, read_fd);
    for (int i = 0; i < 3; i++)
        turn(5);
    int b = new_pipe();
    act(0, read_fd);
    assert(cleaned == 1 && write(a, "late", 4) == 4);
    assert(write(b, "fresh", 5) == 5);
    await(0, 32);
    for (int i = 0; i < 5; i++)
        turn(5);
    frame();
    assert(s->total == 32 && s->status == SW_TASK_RUNNING && cleaned == 2);
    close(a);

    /* And the other way: A's data was there first, but not delivered. */
    a = b;
    assert(write(a, "old", 3) == 3);
    bool ready;
    for (int i = 0; i < 3; i++)
        assert(io_wait(&loop, display[0], 5, &ready) == 0);
    b = new_pipe();
    act(0, read_fd);
    for (int i = 0; i < 5; i++)
        turn(5);
    frame();
    assert(s->total == 32 && s->status == SW_TASK_RUNNING && cleaned == 3);
    close(a);

    /* An error from the kernel. */
    next_fd = open(".", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    act(0, read_fd);
    drain();
    frame();
    assert(s->status == SW_TASK_ERROR && !strcmp(s->error, strerror(EISDIR)));
    assert(cleaned == 5);
    close(b);

    /* Closing with one read active and one on its way out. */
    a = new_pipe();
    act(0, read_fd);
    b = new_pipe();
    act(1, read_fd);
    for (int i = 0; i < 3; i++)
        turn(5);
    act(0, cancel);
    close_all();
    assert(cleaned == 7);
    close(a);
    close(b);
}

/* The steps of an import, each waiting for the one before: the pattern in the
 * book. The helpers stand in for an app's own. */

enum { TAKE = 40 };
enum fault { NO_FAULT, SUBMIT, FINISH_LATER, STOP };

struct import {
    enum { OPEN, READ, PREVIEW, FINISH } next;
    bool (*then)(sw_io *io, void *data);
    int fd, got, drawn;
    char samples[TAKE];
};

static struct {
    enum fault fault;
    int at; /* the step it happens in */
    int opened, read, previewed, finished;
} plan;

static bool import_next(sw_io *io, void *data);

/* Before a step completes: true if it doesn't. */
static bool faulty(sw_io *io, int step) {
    if (plan.at != step || !plan.fault)
        return false;
    enum fault fault = plan.fault;
    plan.fault = NO_FAULT;
    if (fault == FINISH_LATER)
        sw_task_fail(io, "it broke");
    else if (fault == STOP)
        sw_task_cancel(own);
    else
        return false;
    return true;
}

static bool opened(sw_io *io, void *data) {
    plan.opened++;
    return !faulty(io, OPEN) && ((struct import *)data)->then(io, data);
}

static bool open_file(sw_io *io, struct import *s,
                      bool (*then)(sw_io *, void *)) {
    s->then = then;
    return !(plan.fault == SUBMIT && plan.at == OPEN) &&
           sw_io_defer(io, opened);
}

static bool samples_got(sw_io *io, void *data, ptrdiff_t n) {
    struct import *s = data;

    if (faulty(io, READ))
        return false;
    if (n <= 0) {
        sw_task_fail(io, n ? strerror((int)-n) : "the file is too short");
        return false;
    }
    s->got += (int)n;
    if (s->got == TAKE) {
        plan.read++;
        return s->then(io, s);
    }
    if (!sw_io_read(io, s->fd, s->samples + s->got, (size_t)(TAKE - s->got),
                    samples_got))
        sw_task_fail(io, "can't read on");
    return false;
}

static bool read_samples(sw_io *io, struct import *s,
                         bool (*then)(sw_io *, void *)) {
    s->then = then;
    return !(plan.fault == SUBMIT && plan.at == READ) &&
           sw_io_read(io, s->fd, s->samples, TAKE, samples_got);
}

static bool preview_batch(sw_io *io, void *data) {
    struct import *s = data;

    assert(s->got == TAKE); /* never before the samples are there */
    if (faulty(io, PREVIEW))
        return false;
    for (int i = 0; i < 16 && s->drawn < TAKE; i++)
        assert(s->samples[s->drawn++] == 's');
    sw_task_notify(io, &s->drawn);
    if (s->drawn == TAKE) {
        plan.previewed++;
        return s->then(io, s);
    }
    if (!sw_io_defer(io, preview_batch))
        sw_task_fail(io, "can't go on");
    return false;
}

static bool make_preview(sw_io *io, struct import *s,
                         bool (*then)(sw_io *, void *)) {
    s->then = then;
    return !(plan.fault == SUBMIT && plan.at == PREVIEW) &&
           sw_io_defer(io, preview_batch);
}

static bool import_next(sw_io *io, void *data) {
    struct import *s = data;
    bool queued = false;

    switch (s->next) {
    case OPEN:
        s->next = READ;
        queued = open_file(io, s, import_next);
        break;
    case READ:
        s->next = PREVIEW;
        queued = read_samples(io, s, import_next);
        break;
    case PREVIEW:
        s->next = FINISH;
        queued = make_preview(io, s, import_next);
        break;
    case FINISH:
        plan.finished++;
        sw_task_done(io);
        return true;
    }
    if (!queued)
        sw_task_fail(io, "Couldn't schedule the next step");
    return true;
}

static void import_cleanup(void *data) {
    close(((struct import *)data)->fd);
    cleaned++;
}

static void begin_import(sw_io *io, void *state, void *data) {
    struct import *s = state;

    ((struct run *)state)->panel = data;
    sw_task_on_notify(io, updated);
    s->fd = next_fd;
    sw_io_cleanup(io, import_cleanup);
    if (!sw_io_defer(io, import_next))
        sw_task_fail(io, "Couldn't start");
}

static void import_take(sw_task *task, struct panel *p) {
    own = task;
    sw_task_run(task, begin_import, p);
}

static void write_take(int fd) {
    char take[TAKE];

    memset(take, 's', sizeof take);
    for (int i = 0; i < TAKE; i += 8) {
        /* A run that failed has closed its end. */
        assert(write(fd, take, 8) == 8 || errno == EPIPE);
        turn(1);
        turn(1);
    }
}

static void test_import(void) {
    open_all();
    struct seen *s = &app.seen[0];

    memset(&plan, 0, sizeof plan);
    int fd = new_pipe();
    act(0, import_take);
    write_take(fd);
    drain();
    frame();
    assert(s->status == SW_TASK_DONE && cleaned == 1 && s->events == 3);
    assert(plan.opened == 1 && plan.read == 1 && plan.previewed == 1 &&
           plan.finished == 1);
    close(fd);

    /* A file that ends early never gets a preview. */
    memset(&plan, 0, sizeof plan);
    fd = new_pipe();
    act(0, import_take);
    assert(write(fd, "sss", 3) == 3);
    close(fd);
    drain();
    frame();
    assert(s->status == SW_TASK_ERROR && !plan.previewed && cleaned == 2);
    assert(!strcmp(s->error, "the file is too short"));

    static const enum fault faults[] = { SUBMIT, FINISH_LATER, STOP };
    for (int step = OPEN; step < FINISH; step++) {
        for (size_t i = 0; i < sizeof faults / sizeof *faults; i++) {
            memset(&plan, 0, sizeof plan);
            plan.fault = faults[i];
            plan.at = step;
            cleaned = 0;
            fd = new_pipe();
            act(0, import_take);
            write_take(fd);
            drain();
            frame();
            assert(s->status ==
                   (faults[i] == STOP ? SW_TASK_CANCELLED : SW_TASK_ERROR));
            assert(cleaned == 1 && !plan.finished);
            assert(step == PREVIEW || !plan.read);
            assert(!plan.previewed);
            close(fd);
        }
    }

    /* Replaced after each number of turns, so in every step. The second gets
     * all of its own take, and only it finishes. */
    for (int turns = 0; turns < 12; turns++) {
        memset(&plan, 0, sizeof plan);
        cleaned = 0;
        fd = new_pipe();
        char take[TAKE];
        memset(take, 's', sizeof take);
        assert(write(fd, take, TAKE / 2) == TAKE / 2);
        act(0, import_take);
        for (int i = 0; i < turns; i++)
            turn(1);
        int second = new_pipe();
        act(0, import_take);
        assert(write(fd, take, TAKE / 2) == TAKE / 2 || errno == EPIPE);
        write_take(second);
        drain();
        frame();
        assert(s->status == SW_TASK_DONE && plan.finished == 1);
        assert(cleaned == 2 && plan.read == 1);
        close(fd);
        close(second);
    }
    close_all();
}

/* A module of swan run --watch: its scope closes, and the next one's draw goes
 * on with the same handles. */
static int module_calls;

static void call_module(void *data, void (*run)(void *arg), void *arg) {
    assert(data == &module_calls);
    module_calls++;
    run(arg);
}

static void test_reload(void) {
    open_all();
    sw_io *module = sw_io_open(&root, &app, call_module, &module_calls);
    sw_io *before = sw_io_bind(&ui, module);
    assert(before == &root);
    int fd = -1;

    act(0, count_forever);
    act(1, to_app);
    if (ring) {
        fd = new_pipe();
        act(2, read_fd);
    }
    for (int i = 0; i < 3; i++)
        turn(1);
    frame();
    assert(module_calls && app.seen[0].events);
    int calls = module_calls;
    sw_io_close(module);
    /* All cleaned up, by the module's own thread, before it is unloaded. */
    assert(!loop.scopes && !loop.ops);
    assert(cleaned == (ring ? 3 : 2) && module_calls == calls + cleaned);
    calls = module_calls;
    turn(1);
    assert(module_calls == calls);

    module = sw_io_open(&root, &app, call_module, &module_calls);
    sw_io_bind(&ui, module);
    frame();
    assert(app.seen[0].status == SW_TASK_CANCELLED);
    act(0, count_3);
    for (int i = 0; i < 6; i++)
        turn(0);
    frame();
    assert(app.seen[0].status == SW_TASK_DONE);
    close_all();
    if (fd >= 0)
        close(fd);
}

static int local;

/* Kept from the run, and used when none of its callbacks is running. */
static sw_io *kept;

static void begin_kept(sw_io *io, void *state, void *data) {
    kept = io;
    begin_read(io, state, data);
}

static void bad_notify(sw_task *task, struct panel *p) {
    next_fd = STDIN_FILENO;
    sw_task_run(task, begin_kept, p);
    sw_task_notify(kept, &local);
}

static void begin_nobody(sw_io *io, void *state, void *data) {
    (void)state;
    (void)data;
    sw_task_notify(io, &local);
}

static void bad_nobody(sw_task *task, struct panel *p) {
    sw_task_run(task, begin_nobody, p);
}

static void bad_fn(sw_task *task, struct panel *p) {
    sw_task_run(task, NULL, p);
}

static void bad_io(sw_task *task, struct panel *p) {
    (void)task;
    (void)p;
    sw_task_done(&root);
}

static void begin_bad_message(sw_io *io, void *state, void *data) {
    (void)state;
    (void)data;
    sw_task_fail(io, NULL);
}

static void bad_message(sw_task *task, struct panel *p) {
    sw_task_run(task, begin_bad_message, p);
}

static void test_misuse(void) {
    void (*const acts[])(sw_task *, struct panel *) = { bad_notify, bad_io,
                                                        bad_message, bad_nobody,
                                                        bad_fn };

    for (size_t i = 0; i < sizeof acts / sizeof *acts; i++) {
        pid_t child = fork();
        assert(child >= 0);
        if (!child) {
            fclose(stderr);
            ring = false;
            open_all();
            act(0, acts[i]);
            _exit(0);
        }
        int status;
        assert(waitpid(child, &status, 0) == child);
        assert(WIFSIGNALED(status) && WTERMSIG(status) == SIGABRT);
    }
}

static void test_all(void) {
    test_status();
    test_cancel();
    test_notify();
    test_begin();
    test_state();
    test_removal();
    test_reload();
}

_Static_assert(sizeof(struct count) <= sizeof((struct run *)0)->part &&
                   sizeof(struct reader) <= sizeof((struct run *)0)->part &&
                   sizeof(struct import) <= sizeof((struct run *)0)->part,
               "part is too small");

int main(void) {
    signal(SIGPIPE, SIG_IGN);
    test_all();
    test_misuse();
    int error = io_loop_open(&loop);
    if (error) {
        printf("task-test: no io_uring here (%s); skipped reads\n",
               strerror(-error));
        return 0;
    }
    io_loop_close(&loop);
    assert(pipe2(display, O_CLOEXEC) == 0);
    ring = true;
    test_all();
    test_reads();
    test_import();
    assert(!stale);
    puts("task-test: ok");
    return 0;
}
