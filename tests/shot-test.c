#define _POSIX_C_SOURCE 200809L
#include "stb_image.h"
#include "ui.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static bool tick(sw_io *io, void *state) {
    (void)io;
    ++*(int *)state;
    return false;
}

static void start(sw_io *io, void *state) {
    (void)state;
    assert(sw_io_every(io, 1000, tick));
}

static void draw(sw_ui *ui, void *state) {
    int ticks = *(int *)state;
    /* There is no desktop or clipboard here. */
    const sw_workspace *list;
    assert(sw_workspaces(ui, &list) == -1);
    assert(!*sw_active_title(ui) && !sw_copy(ui, "text"));
    sw_go_to_workspace(ui, 1);
    sw_div(ui, sw_s.flex_row, sw_s.p(1), sw_s.bg.primary, sw_s.rounded.md) {
        sw_space(ui, 30 + ticks, 17);
    }
    sw_space(ui, 10, 5);
}

static void check_shot(const char *path, int width, int height, int scale,
                       int ticks) {
    int state = 0;
    sw_app app = {
        .width = width,
        .height = height,
        .draw = draw,
        .state = &state,
        .start = start,
    };
    assert(sw_run(&app) == 0);
    assert(state == ticks);
    int w, h, channels;
    unsigned char *rgb = stbi_load(path, &w, &h, &channels, 3);
    assert(rgb);
    /* Root padding (16), row padding (8), root gap (8) and two spaces. */
    int logical_w = width ? width : 54 + ticks;
    int logical_h = height ? height : 54;
    assert(w == logical_w * scale && h == logical_h * scale);

    sw_ui ui;
    assert(ui_init(&ui, &app));
    ui.width = logical_w;
    ui.height = logical_h;
    ui_set_scale(&ui, scale * 120);
    uint32_t *pixels = malloc((size_t)w * h * sizeof *pixels);
    assert(pixels);
    ui_render(&ui, pixels, w, h);
    for (int i = 0; i < w * h; i++) {
        assert(rgb[3 * i] == (unsigned char)(pixels[i] >> 16));
        assert(rgb[3 * i + 1] == (unsigned char)(pixels[i] >> 8));
        assert(rgb[3 * i + 2] == (unsigned char)pixels[i]);
    }
    free(pixels);
    ui_free(&ui);
    stbi_image_free(rgb);
}

static void draw_glass(sw_ui *ui, void *state) {
    (void)state;
    sw_space(ui, 20, 20, sw_s.bg.error, sw_s.bg_opacity(40));
}

/* The picture of a transparent window has straight alpha. */
static void check_clear(const char *path) {
    assert(sw_run(&(sw_app){ .width = 36,
                             .height = 36,
                             .theme = "light",
                             .draw = draw_glass,
                             .style = sw_s.bg.transparent }) == 0);
    int w, h, channels;
    unsigned char *rgba = stbi_load(path, &w, &h, &channels, 4);
    assert(rgba && w == 36 && h == 36 && channels == 4);
    uint32_t color = sw_theme_find("light")->colors[SW_ERROR];
    const unsigned char *middle = rgba + 4 * (18 * 36 + 18);
    assert(!rgba[3] && middle[3] == 102);
    for (int i = 0; i < 3; i++)
        assert(abs(middle[i] - (int)(color >> (16 - 8 * i) & 255)) <= 2);
    stbi_image_free(rgba);
}

static bool step(void *state) {
    return ++*(int *)state < 40;
}

static void draw_time(sw_ui *ui, void *state) {
    (void)state;
    assert(sw_time(ui) == 0.5f);
    sw_space(ui, 10, 10);
}

/* A shot after some seconds has done their steps, until one said to stop. */
static void check_steps(int rate, int expected) {
    int steps = 0;
    setenv("SWAN_SHOT_TIME", "0.5", 1);
    assert(sw_run(&(sw_app){ .draw = draw_time,
                             .state = &steps,
                             .step = step,
                             .steps_per_second = rate }) == 0);
    assert(steps == expected);
    unsetenv("SWAN_SHOT_TIME");
}

struct form {
    char name[16], note[32];
    int clicks, saves, width;
    bool over, moved;
};

static void draw_form(sw_ui *ui, void *state) {
    struct form *f = state;
    sw_pointer p;
    f->width = sw_window_rect(ui).w;
    sw_input(ui, f->name, sizeof f->name);
    sw_textarea(ui, f->note, sizeof f->note);
    f->clicks += sw_btn(ui, "Add");
    f->saves += sw_shortcut(ui, "ctrl+s");
    f->moved |= sw_key_held(ui, "right");
    sw_label(ui, "Here", sw_s.pointer(&p));
    f->over = p.over;
    sw_btn(ui, "Too long for it", sw_s.w(10));
    sw_div(ui, sw_s.overflow_y_auto, sw_s.h(5)) {
        sw_space(ui, 10, 50); /* it scrolls, so this is fine */
    }
    sw_space(ui, 10, 10, sw_s.absolute, sw_s.right(-1));
}

/* The state after this input, and what swan said about it. */
static struct form check_input(const char *input, bool ok, char *said,
                               size_t size) {
    struct form f = { 0 };
    FILE *log = tmpfile();
    int saved = dup(2);
    assert(log && saved >= 0);
    fflush(stderr);
    dup2(fileno(log), 2);
    setenv("SWAN_SHOT_INPUT", input, 1);
    int status = sw_run_shot(&(sw_app){
        .width = 300, .height = 300, .draw = draw_form, .state = &f });
    unsetenv("SWAN_SHOT_INPUT");
    fflush(stderr);
    dup2(saved, 2);
    close(saved);
    rewind(log);
    said[fread(said, 1, size - 1, log)] = 0;
    fclose(log);
    assert((status == 0) == ok);
    return f;
}

static void check_inputs(void) {
    char said[1024];
    struct form letters = check_input("key tab\nkey a\nkey shift+a\ntype b",
                                      true, said, sizeof said);
    assert(!strcmp(letters.name, "aAb"));
    const char *keys[] = { "ctrl+up", "ctrl+down", "page_up", "page_down" };
    for (int i = 0; i < 4; i++) {
        char input[256];
        snprintf(input, sizeof input,
                 "key tab\nkey tab\ntype a\nkey enter\ntype b\nkey enter\ntype "
                 "c\nkey enter\ntype d\nkey enter\ntype e\nkey up\nkey up\nkey "
                 "%s\ntype X",
                 keys[i]);
        struct form lines = check_input(input, true, said, sizeof said);
        const int positions[] = { 3, 7, 1, 9 };
        assert(lines.note[positions[i]] == 'X');
    }
    struct form f = check_input("key tab\ntype a\u00e9b\nkey left\nkey delete\n"
                                "key tab\ntype one\nkey enter\nkey space\n"
                                "type x y\nkey shift+home\nkey backspace\n"
                                "key ctrl+z\nkey ctrl+s\nclick Add\nclick Add\n"
                                "hover Here",
                                true, said, sizeof said);
    assert(!strcmp(f.name, "a\u00e9"));
    assert(!strcmp(f.note, "one\n x y"));
    assert(f.clicks == 2 && f.saves == 1 && f.over && !f.moved);
    /* The one warning. */
    assert(strstr(said, "\"Too long for it\" is cut off: it needs "));
    assert(strstr(said, "shot-test.c:"));
    assert(strchr(said, '\n') == strrchr(said, '\n'));

    /* Without a field, letters are keys. */
    setenv("SWAN_SHOT_SIZE", "200x310", 1);
    f = check_input("key right\nclick 20,20\ntype z\nkey escape\nkey ctrl+s",
                    true, said, sizeof said);
    assert(f.moved && f.saves == 1 && f.width == 200);
    assert(!strcmp(f.name, "z"));
    unsetenv("SWAN_SHOT_SIZE");

    check_input("click Subtract", false, said, sizeof said);
    assert(strstr(said, "nothing to click says \"Subtract\""));
    check_input("click Here\nkey hyper", false, said, sizeof said);
    assert(strstr(said, "no key is called \"hyper\""));
    check_input("press x", false, said, sizeof said);
    assert(strstr(said, "can't do \"press\""));
    setenv("SWAN_SHOT_SIZE", "200x310px", 1);
    check_input("", false, said, sizeof said);
    assert(strstr(said, "SWAN_SHOT_SIZE must be"));
    unsetenv("SWAN_SHOT_SIZE");
}

static void draw_limited(sw_ui *ui, void *state) {
    *(sw_rect *)state = sw_window_rect(ui);
    sw_space(ui, 150, 60);
}

/* A window has at most the app's largest size, whether a shot asks for more
 * or the content does. */
static void check_limit(const char *path) {
    sw_rect seen;
    sw_app app = {
        .max_width = 120,
        .max_height = 90,
        .state = &seen,
        .draw = draw_limited,
    };
    static const struct {
        const char *asked;
        int width, height;
    } cases[] = {
        { "400x300", 120, 90 },
        { "100x300", 100, 90 },
        { "400x80", 120, 80 },
        { "", 120, 76 }, /* 60 and the padding */
    };
    for (size_t i = 0; i < sizeof cases / sizeof *cases; i++) {
        int w, h, channels;
        setenv("SWAN_SHOT_SIZE", cases[i].asked, 1);
        assert(sw_run(&app) == 0);
        assert(stbi_info(path, &w, &h, &channels));
        assert(w == cases[i].width && h == cases[i].height);
        assert(seen.w == w && seen.h == h);
    }
    /* 0 is no limit in that direction. */
    app.max_height = 0;
    setenv("SWAN_SHOT_SIZE", "400x300", 1);
    assert(sw_run(&app) == 0 && seen.w == 120 && seen.h == 300);
    unsetenv("SWAN_SHOT_SIZE");
}

/* Largest sizes that sw_run refuses, and what it says. */
static void check_limit_errors(void) {
    static const sw_app wrong[] = {
        { .draw = draw, .max_width = -1 },
        { .draw = draw, .max_height = -1 },
        { .draw = draw, .width = 200, .max_width = 199 },
        { .draw = draw, .height = 200, .max_height = 199 },
    };
    for (size_t i = 0; i < sizeof wrong / sizeof *wrong; i++) {
        char said[512] = { 0 };
        FILE *file = tmpfile();
        int old = dup(STDERR_FILENO);
        assert(file && old >= 0);
        assert(dup2(fileno(file), STDERR_FILENO) >= 0);
        int status = sw_run(&wrong[i]);
        assert(dup2(old, STDERR_FILENO) >= 0);
        close(old);
        rewind(file);
        assert(fread(said, 1, sizeof said - 1, file) > 0);
        fclose(file);
        assert(status != 0);
        assert(strstr(said, "app.max_width and app.max_height can't be"));
    }
}

/* A search in batches of ten, as in the book: shots give it turns, not time. */
struct finder {
    char query[16], searched[16];
    int end, searches, scanned;
    sw_task_status status;
};

struct scan {
    int next, end, told;
};

static bool scan_next(sw_io *io, void *data) {
    struct scan *s = data;

    s->next += 10;
    sw_task_notify(io, &s->next);
    if (s->next == s->end)
        sw_task_done(io);
    else if (!sw_io_defer(io, scan_next))
        sw_task_fail(io, "can't go on");
    return false;
}

static void scanned(void *state, const void *event) {
    ((struct scan *)state)->told = *(const int *)event;
}

static bool scan(sw_io *io, void *state) {
    (void)state;
    sw_task_on_notify(io, scanned);
    assert(sw_io_defer(io, scan_next));
    return true;
}

static void draw_finder(sw_ui *ui, void *state) {
    struct finder *f = state;
    sw_task *task = sw_task(ui, struct scan);

    if (sw_input(ui, f->query, sizeof f->query, sw_s.debounce(300),
                 sw_s.autofocus)) {
        snprintf(f->searched, sizeof f->searched, "%s", f->query);
        f->searches++;
        sw_task_run(task, scan, &(struct scan){ .end = f->end });
    }
    if (sw_btn(ui, "Cancel"))
        sw_task_cancel(task);
    f->status = task->status;
    f->scanned = ((const struct scan *)task->state)->told;
}

static struct finder find(const char *ticks, int end, const char *input) {
    struct finder f = { .end = end };

    setenv("SWAN_SHOT_TICKS", ticks, 1);
    setenv("SWAN_SHOT_INPUT", input, 1);
    assert(
        sw_run_shot(&(sw_app){
            .width = 300, .height = 200, .draw = draw_finder, .state = &f }) ==
        0);
    unsetenv("SWAN_SHOT_TICKS");
    unsetenv("SWAN_SHOT_INPUT");
    return f;
}

static void check_tasks(void) {
    /* The typing settles once. */
    struct finder f = find("10", 30, "type swan");
    assert(f.searches == 1 && !strcmp(f.searched, "swan"));
    assert(f.scanned == 30 && f.status == SW_TASK_DONE);
    f = find("1", 10000, "type sw\ntype an\nclick Cancel");
    assert(f.searches == 2 && !strcmp(f.searched, "swan"));
    assert(f.scanned && f.scanned < 10000 && f.status == SW_TASK_CANCELLED);
}

/* A clock and a task of each kind, for wait and hold. */
struct waiter {
    int64_t start, now;
    int calls, steps;
    int percent;
    sw_task_status work, nap;
    bool late;
};

struct part {
    int percent;
};

static bool look_at_clock(sw_io *io, void *state) {
    struct waiter *w = state;
    (void)io;
    w->now = sw_now_ms();
    w->calls++;
    return true;
}

static bool wait_done(sw_io *io, void *state) {
    (void)io;
    ((struct waiter *)state)->late = true;
    return true;
}

static bool wait_step(void *state) {
    return ++((struct waiter *)state)->steps < 30;
}

static void wait_start(sw_io *io, struct waiter *w) {
    w->start = w->now = sw_now_ms();
    assert(sw_io_every(io, 100, look_at_clock));
    assert(sw_io_after(io, 700, wait_done));
}

static void work_part(sw_thread *thread, void *state) {
    struct part *p = state;
    int64_t end = sw_now_ms() + 2;
    while (sw_now_ms() < end) { /* the clock goes on in here */
    }
    for (p->percent = 10; p->percent < 100; p->percent += 10) {
        sw_thread_show(thread);
        if (sw_thread_cancelled(thread))
            return;
    }
}

static bool nap_over(sw_io *io, void *state) {
    (void)state;
    sw_task_done(io);
    return true;
}

static bool nap(sw_io *io, void *state) {
    (void)state;
    assert(sw_io_after(io, 2000, nap_over));
    return true;
}

static sw_io *wait_io;

static void begin(sw_io *io, void *state) {
    (void)state;
    wait_io = io;
}

static void draw_waiter(sw_ui *ui, void *state) {
    struct waiter *w = state;
    sw_task *work = sw_task(ui, struct part), *rest = sw_task(ui, struct part);

    if (sw_btn(ui, "Start"))
        wait_start(wait_io, w);
    if (sw_btn(ui, "Work"))
        sw_task_run_thread(work, work_part, NULL);
    if (sw_btn(ui, "Nap"))
        sw_task_run(rest, nap, NULL);
    if (sw_btn(ui, "Cancel"))
        sw_task_cancel(work);
    w->work = work->status;
    w->nap = rest->status;
    w->percent = ((const struct part *)work->state)->percent;
}

static struct waiter wait_for(const char *input, bool ok) {
    struct waiter w = { 0 };

    setenv("SWAN_SHOT_INPUT", input, 1);
    assert((sw_run_shot(&(sw_app){ .width = 300,
                                   .height = 200,
                                   .start = begin,
                                   .step = wait_step,
                                   .steps_per_second = 10,
                                   .draw = draw_waiter,
                                   .state = &w }) == 0) == ok);
    unsetenv("SWAN_SHOT_INPUT");
    return w;
}

static void check_wait(void) {
    struct waiter w = wait_for("click Start", true);
    assert(w.calls == 1 && w.now == w.start && !w.late);
    w = wait_for("wait 1\nclick Start\nwait 0.5", true);
    assert(w.calls == 6 && w.now - w.start == 500 && !w.late);
    w = wait_for("click Start\nwait 0.5\nwait 0.5", true);
    assert(w.calls == 11 && w.now - w.start == 1000 && w.late);
    assert(w.steps == 10);
    /* A long one draws less, but calls each. */
    w = wait_for("click Start\nwait 3600", true);
    assert(w.calls == 36001 && w.now - w.start == 3600000);
    wait_for("wait soon", false);
    wait_for("wait -1", false);
}

static void check_hold(void) {
    struct waiter w = wait_for("click Work\nclick Nap", true);
    assert(w.work == SW_TASK_DONE && w.percent == 100);
    assert(w.nap == SW_TASK_DONE);
    w = wait_for("tasks hold\nclick Work\nclick Nap\nwait 1", true);
    assert(w.work == SW_TASK_RUNNING && w.percent == 10);
    assert(w.nap == SW_TASK_RUNNING);
    w = wait_for("tasks hold\nclick Nap\nwait 2", true);
    assert(w.nap == SW_TASK_DONE);
    w = wait_for("tasks hold\nclick Work\nclick Cancel", true);
    assert(w.work == SW_TASK_CANCELLED && w.percent == 10);
    w = wait_for("tasks hold\nclick Work\nclick Work\ntasks run", true);
    assert(w.work == SW_TASK_DONE && w.percent == 100);
    wait_for("tasks stop", false);
}

int main(int argc, char **argv) {
    assert(sw_run(&(sw_app){ .draw = draw, .max_fps = -1 }) != 0);
    assert(sw_run(&(sw_app){ .draw = draw, .steps_per_second = 60 }) != 0);
    check_limit_errors();
    assert(argc == 2);
    setenv("WAYLAND_DISPLAY", "/nonexistent/swan-test", 1);
    setenv("SWAN_SHOT", argv[1], 1);
    unsetenv("SWAN_SHOT_SCALE");
    unsetenv("SWAN_SHOT_TICKS");
    unsetenv("SWAN_THEME");
    setenv("HOME", "/nonexistent", 1); /* nor the desktop's theme */
    unsetenv("XDG_STATE_HOME");
    unsetenv("SWAN_SHOT_TIME");
    unsetenv("SWAN_SHOT_SIZE");
    unsetenv("SWAN_SHOT_INPUT");
    check_inputs();
    check_tasks();
    check_wait();
    check_hold();
    check_steps(0, 30);
    check_steps(20, 10);
    check_steps(200, 40);
    check_clear(argv[1]);
    check_limit(argv[1]);
    check_shot(argv[1], 0, 0, 1, 1);
    check_shot(argv[1], 100, 0, 1, 1);
    setenv("SWAN_THEME", "light", 1);
    setenv("SWAN_SHOT_SCALE", "2", 1);
    setenv("SWAN_SHOT_TICKS", "3", 1);
    check_shot(argv[1], 0, 70, 2, 3);
    check_shot(argv[1], 120, 80, 2, 3);
    puts("shot-test: ok");
    return 0;
}
