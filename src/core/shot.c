/* Headless first frame. PNG with one stored deflate block per scanline,
 * so we only need one row of scratch space and no compression library. */
#define _GNU_SOURCE
#include "shot.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void png_u32(unsigned char *out, uint32_t v) {
    for (int i = 0; i < 4; i++)
        out[i] = (unsigned char)(v >> (24 - i * 8));
}

static bool png_chunk(FILE *f, const char *tag, const unsigned char *data,
                      size_t len) {
    unsigned char header[8], tail[4];
    png_u32(header, (uint32_t)len);
    memcpy(header + 4, tag, 4);
    uint32_t crc = UINT32_MAX;
    for (size_t i = 0; i < len + 4; i++) {
        crc ^= i < 4 ? header[4 + i] : data[i - 4];
        for (int bit = 0; bit < 8; bit++)
            crc = (crc >> 1) ^ ((crc & 1) ? 0xedb88320u : 0);
    }
    png_u32(tail, ~crc);
    return fwrite(header, 1, 8, f) == 8 &&
           (!len || fwrite(data, 1, len, f) == len) &&
           fwrite(tail, 1, 4, f) == 4;
}

/* size is 3 bytes for each pixel, or 4 with alpha. */
static bool shot_png(FILE *f, const uint32_t *pixels, int w, int h, int size,
                     unsigned char *row) {
    /* 8-bit RGB or RGBA */
    unsigned char header[13] = { [8] = 8, [9] = size == 4 ? 6 : 2 };
    png_u32(header, w);
    png_u32(header + 4, h);
    const unsigned char zlib[] = { 0x78, 0x01 };
    if (fwrite("\211PNG\r\n\032\n", 1, 8, f) != 8 ||
        !png_chunk(f, "IHDR", header, sizeof header) ||
        !png_chunk(f, "IDAT", zlib, sizeof zlib))
        return false;

    unsigned len = 1 + size * w;
    row[1] = len;
    row[2] = len >> 8;
    row[3] = ~row[1];
    row[4] = ~row[2];
    row[5] = 0; /* filter: none */
    uint32_t a = 1, b = 0;
    for (int y = 0; y < h; y++) {
        row[0] = y == h - 1; /* BFINAL */
        for (int x = 0; x < w; x++) {
            uint32_t argb = *pixels++, a = argb >> 24;
            unsigned char *out = row + 6 + size * x;
            for (int i = 0; i < 3; i++) {
                uint32_t c = argb >> (16 - 8 * i) & 0xff;
                /* A PNG has straight alpha. */
                out[i] = size == 4 && a ? (c * 255 + a / 2) / a : c;
            }
            if (size == 4)
                out[3] = a;
        }
        /* Adler-32 includes the filter byte, not the block header. */
        for (unsigned i = 5; i < len + 5; i++) {
            a = (a + row[i]) % 65521;
            b = (b + a) % 65521;
        }
        if (!png_chunk(f, "IDAT", row, len + 5))
            return false;
    }
    unsigned char sum[4];
    png_u32(sum, (b << 16) | a);
    return png_chunk(f, "IDAT", sum, sizeof sum) &&
           png_chunk(f, "IEND", NULL, 0);
}

static int shot_option(const char *name, int max) {
    const char *s = getenv(name);
    if (!s || !*s)
        return 1;
    char *end;
    long n = strtol(s, &end, 10);
    if (*end || n < 1 || n > max) {
        fprintf(stderr, "swan: %s must be an integer from 1 to %d\n", name,
                max);
        return 0;
    }
    return (int)n;
}

/* A task that began while drawing has had no turn yet. Reads aren't waited for,
 * as with the app's own. */
static void run_tasks(struct io_loop *loop, int ticks) {
    if (loop->hold) /* then they only go on with --wait */
        return;
    for (int i = 0; loop->scopes && i < ticks; i++)
        io_tick_tasks(loop);
}

/* --tasks hold: a function of sw_io_thread gets a thread after all, which stops
 * where it first tells something. Only one of the two threads runs at a time,
 * until it is let go. */

static void hold_park(sw_thread *w) {
    if (w->hold->parked)
        return;
    w->hold->parked = true;
    sem_post(&w->hold->stopped);
    while (sem_wait(&w->hold->go) != 0) {
    }
}

static void hold_let_go(sw_thread *w) {
    sem_post(&w->hold->go);
}

static void *hold_thread(void *data) {
    sw_thread *w = data;

    w->run(w, w->data);
    atomic_store_explicit(&w->finished, true, memory_order_release);
    if (!w->hold->parked)
        sem_post(&w->hold->stopped);
    return NULL;
}

static void hold_join(sw_thread *w) {
    if (w->started)
        pthread_join(w->thread, NULL);
    w->started = false;
}

static void hold_work(struct io_loop *loop, sw_thread *w) {
    struct work_hold *hold = calloc(1, sizeof *hold);

    if (!hold)
        abort();
    hold->park = hold_park;
    hold->let_go = hold_let_go;
    sem_init(&hold->stopped, 0, 0);
    sem_init(&hold->go, 0, 0);
    w->hold = hold;
    loop->work_join = hold_join;
    w->started = pthread_create(&w->thread, NULL, hold_thread, w) == 0;
    if (!w->started) {
        fprintf(stderr, "swan: couldn't start a thread for --tasks hold\n");
        exit(1);
    }
    while (sem_wait(&hold->stopped) != 0) {
    }
}

/* What a shot does before the picture is taken: the input, a line for each. */

const char *shot_broken(const struct actor *a) {
    const sw_app *app = a->ui->app;
    return app->rules ? app->rules(app->state) : NULL;
}

static void settle_input(struct actor *a) {
    ui_settle(a->ui, a->pixels, a->width, a->height);
    /* No time passes, but what this began can be due already: a new timer has
     * its first call before the next draw. */
    bool redraw = io_tick_time(a->loop);
    if (redraw || a->loop->scopes) {
        run_tasks(a->loop, a->ticks);
        ui_settle(a->ui, a->pixels, a->width, a->height);
    }
}

/* Between two lines the user pauses for as long as sw_s.debounce wants. */
static void settle_debounce(struct actor *a) {
    for (int i = 0; a->ui->debounce_at && i < 16; i++) {
        a->ui->frame_ms = a->ui->debounce_at;
        settle_input(a);
    }
}

/* Time passes, as in the window: the timers that are due are called, the steps
 * done, and what asks for it is drawn, though not more than 1000 times. */
static bool act_wait(struct actor *a, const char *text) {
    sw_ui *ui = a->ui;
    const sw_app *app = ui->app;
    char *rest;
    double seconds = strtod(text, &rest);

    if (rest == text || *rest || !(seconds >= 0 && seconds <= 86400)) {
        fprintf(stderr,
                "swan: SWAN_SHOT_INPUT: can't wait \"%s\"; give seconds, from "
                "0 to 86400\n",
                text);
        return false;
    }
    int64_t start = io_now(), now = start, drawn = start;
    int64_t end = start + (int64_t)(seconds * 1000 + 0.5);
    int64_t gap = (end - start) / 1000;
    int64_t frame_ms = ui->frame_ms;
    float time = ui->time;
    int rate = app->steps_per_second ? app->steps_per_second : 60;
    int64_t steps = 0;
    bool moves = app->step, redraw = false, woke = false;

    while (now < end) {
        int64_t next = io_next(a->loop, end);
        int64_t step_at = start + (steps + 1) * 1000 / rate;
        if (moves && step_at < next)
            next = step_at > now ? step_at : now;
        now = next;
        io_stop_clock(now);
        ui->frame_ms = frame_ms + (now - start);
        ui->time = time + (float)(now - start) / 1000;
        while (moves && start + (steps + 1) * 1000 / rate <= now) {
            steps++;
            moves = app->step(app->state);
            redraw = true;
        }
        woke |= io_tick_time(a->loop);
        redraw |= woke;
        now = io_now(); /* a thread's function took some */
        if (shot_broken(a) || (a->turns && !--a->turns))
            break;
        if (redraw && now - drawn >= gap) {
            ui_settle(ui, a->pixels, a->width, a->height);
            drawn = now;
            if (woke && !moves && app->step) { /* it can move again */
                moves = true;
                steps = (now - start) * rate / 1000;
            }
            redraw = woke = false;
        }
    }
    ui_settle(ui, a->pixels, a->width, a->height);
    return true;
}

/* The computer sleeps: the clock goes on, but no timer is called until after.
 */
static bool act_sleep(struct actor *a, const char *text) {
    char *rest;
    double seconds = strtod(text, &rest);

    if (rest == text || *rest || !(seconds >= 0 && seconds <= 86400)) {
        fprintf(stderr,
                "swan: SWAN_SHOT_INPUT: can't sleep \"%s\"; give seconds, from "
                "0 to 86400\n",
                text);
        return false;
    }
    int64_t ms = (int64_t)(seconds * 1000 + 0.5);
    io_stop_clock(io_now() + ms);
    a->ui->frame_ms += ms;
    settle_input(a);
    return true;
}

/* Whether tasks run to their end, as they do unless told, or are left where
 * they first show something. */
static bool act_tasks(struct actor *a, const char *what) {
    if (!strcmp(what, "hold")) {
        a->loop->hold = hold_work;
    } else if (!strcmp(what, "run")) {
        a->loop->hold = NULL;
        io_finish_held(a->loop);
        settle_input(a);
    } else {
        fprintf(stderr,
                "swan: SWAN_SHOT_INPUT: tasks can hold or run, not \"%s\"\n",
                what);
        return false;
    }
    return true;
}

static void type_letter(sw_ui *ui, const char *letter, size_t len) {
    struct edit_event ev = { .op = EDIT_INSERT };

    if (ui->focus) {
        memcpy(ev.text, letter, len);
        ui_edit(ui, ev);
    } else {
        char name[8] = "";
        memcpy(name, letter, len);
        ui_key(ui, 0, *name == ' ' ? "space" : name);
    }
}

static bool act_type(struct actor *a, const char *text) {
    if (!a->ui->focus && !a->ui->wants_keys) {
        fprintf(stderr,
                "swan: SWAN_SHOT_INPUT: no text field has the focus for "
                "\"%s\"; click one first\n",
                text);
        return false;
    }
    while (*text) {
        const char *letter = text;
        utf8_next(&text);
        type_letter(a->ui, letter, (size_t)(text - letter));
        settle_input(a);
    }
    return true;
}

/* As the window has it, in type_key, but by name instead of by symbol. */
static bool act_key(struct actor *a, const char *keys) {
    static const struct {
        const char *name;
        enum edit_op op;
        bool ctrl, far;
    } edits[] = {
        { "enter", EDIT_SUBMIT, false, false },
        { "left", EDIT_LEFT, false, false },
        { "right", EDIT_RIGHT, false, false },
        { "up", EDIT_UP, false, false },
        { "down", EDIT_DOWN, false, false },
        { "page_up", EDIT_UP, false, true },
        { "page_down", EDIT_DOWN, false, true },
        { "home", EDIT_HOME, false, false },
        { "end", EDIT_END, false, false },
        { "backspace", EDIT_BACKSPACE, false, false },
        { "delete", EDIT_DELETE, false, false },
        { "a", EDIT_ALL, true, false },
        { "c", EDIT_COPY, true, false },
        { "x", EDIT_CUT, true, false },
        { "z", EDIT_UNDO, true, false },
        { "y", EDIT_REDO, true, false },
    };
    sw_ui *ui = a->ui;
    unsigned mods;
    const char *name = ui_read_key(keys, &mods);

    if (!name) {
        fprintf(stderr,
                "swan: SWAN_SHOT_INPUT: no key is called \"%s\"; write it like "
                "\"ctrl+s\", \"f5\" or \"page_up\"\n",
                keys);
        return false;
    }
    bool ctrl = mods & UI_CTRL, shift = mods & UI_SHIFT;
    bool typing = ui->focus && !(mods & UI_ALT);
    bool tab = !strcmp(name, "tab") && !ctrl && !(mods & UI_ALT);
    size_t i = 0, count = sizeof edits / sizeof *edits;

    for (; i < count; i++)
        if (!strcmp(name, edits[i].name) && (ctrl || !edits[i].ctrl))
            break;
    if (tab && ui_indents(ui)) {
        ui_edit(ui, (struct edit_event){ .op = EDIT_TAB, .shift = shift });
    } else if (tab && ui->has_inputs) {
        ui_tab(ui, shift);
    } else if (typing && i < count) {
        bool vertical = edits[i].op == EDIT_UP || edits[i].op == EDIT_DOWN;
        bool redo = edits[i].op == EDIT_UNDO && shift;
        ui_edit(ui,
                (struct edit_event){ .op = redo ? EDIT_REDO : edits[i].op,
                                     .shift = shift,
                                     .far = vertical ? edits[i].far : ctrl });
    } else if (typing && !ctrl && (!name[1] || !strcmp(name, "space"))) {
        char letter = name[1] ? ' ' : name[0];
        if (shift && letter >= 'a' && letter <= 'z')
            letter -= 'a' - 'A';
        type_letter(ui, &letter, 1);
    } else {
        if (!strcmp(name, "escape"))
            ui->focus = UI_NO_WIDGET;
        ui_key(ui, mods, name);
    }
    ui_hold(ui, 1, name);
    settle_input(a);
    if (ui_hold(ui, 1, NULL) && ui->wants_held)
        settle_input(a);
    return true;
}

/* What swan agent reads afterwards: a line for each thing, "done" last. An app
 * can end at any moment, so each is in the file before the next. */
static FILE *result_open(void) {
    const char *path = getenv("SWAN_SHOT_RESULT");

    return path && *path ? fopen(path, "ae") : NULL;
}

static void result_line(const char *kind, const char *text) {
    FILE *f = result_open();

    if (f) {
        fprintf(f, "%s%s%s\n", kind, *text ? " " : "", text);
        fclose(f);
    }
}

/* "button:OK" is an OK with that role. Before the colon has to be a role, as
 * "12:34" is only text. */
struct want {
    int role; /* the length of the role at where, or 0 */
    const char *where, *text;
};

static struct want read_want(const char *where) {
    static const char *const roles[] = {
        "button", "checkbox", "collapse", "custom", "div",   "input",
        "label",  "pad",      "radio",    "range",  "space", "stepper",
        "tab",    "text",     "textarea", "toggle",
    };
    int len = (int)strcspn(where, ":");

    for (size_t i = 0; where[len] && i < sizeof roles / sizeof *roles; i++)
        if ((int)strlen(roles[i]) == len && !strncmp(where, roles[i], len))
            return (struct want){ len, where, where + len + 1 };
    return (struct want){ 0, where, where };
}

/* The best item with this text: in sight and enabled, if there is one. */
struct search {
    struct want want;
    int rank, other_rank;
    struct ui_item item;  /* if rank */
    struct ui_item other; /* if other_rank: with another role */
};

static bool in_sight_of(const struct ui_item *item) {
    return item->shown.w > 0 && item->shown.h > 0;
}

static bool look_at_item(void *data, const struct ui_item *item) {
    struct search *s = data;
    const struct want *want = &s->want;
    int rank = 1 + 2 * in_sight_of(item) + !item->disabled;

    if (strcmp(item->text, want->text) != 0)
        return false;
    if (want->role && ((int)strlen(item->role) != want->role ||
                       strncmp(item->role, want->where, want->role) != 0)) {
        if (rank > s->other_rank) {
            s->other_rank = rank;
            s->other = *item;
        }
    } else if (rank > s->rank) {
        s->rank = rank;
        s->item = *item;
    }
    return false;
}

static struct search find_item(sw_ui *ui, const char *where) {
    struct search s = { .want = read_want(where) };

    ui_items(ui, look_at_item, &s);
    return s;
}

/* 'button "OK" is at 8,40 (form.c:12)' */
static void say_place(const struct ui_item *item, const char *is) {
    fprintf(stderr, "%s \"%.60s\" %s at %d,%d", item->role, item->text, is,
            item->box.x, item->box.y);
    if (item->site)
        fprintf(stderr, " (%s)", item->site);
}

/* What was expected isn't there: say why, after the step. */
static void say_missing(sw_ui *ui, const char *step, const struct search *s,
                        bool enabled) {
    fprintf(stderr, "swan: %s: ", step);
    if (s->rank && !in_sight_of(&s->item))
        say_place(&s->item, "is out of view,");
    else if (s->rank && enabled)
        say_place(&s->item, "is disabled,");
    else if (s->other_rank)
        say_place(&s->other, "is the only one,");
    else
        fprintf(stderr, "nothing says \"%s\"", s->want.text);
    fprintf(stderr, ", in %d x %d with %s\n", ui->width, ui->height,
            ui->theme->name ? ui->theme->name : "the desktop's theme");
}

static bool act_expect(struct actor *a, const char *step, const char *what,
                       const char *where) {
    struct search s = find_item(a->ui, where);
    bool enabled = !strcmp(what, "enabled");

    if (!strcmp(what, "absent")) {
        if (!s.rank)
            return true;
        fprintf(stderr, "swan: %s: ", step);
        say_place(&s.item, in_sight_of(&s.item) ? "is" : "is out of view, but");
        fprintf(stderr, ", in %d x %d with %s\n", a->ui->width, a->ui->height,
                a->ui->theme->name ? a->ui->theme->name
                                   : "the desktop's theme");
        return false;
    }
    if (s.rank && in_sight_of(&s.item) && !(enabled && s.item.disabled))
        return true;
    say_missing(a->ui, step, &s, enabled);
    return false;
}

/* The middle of what has this text, or of what has it as its title or with a
 * role. Without a role, a text comes first, as part of a control has one. */
static bool find_place(sw_ui *ui, const char *where, bool click, float *x,
                       float *y) {
    if (!read_want(where).role && ui_find_text(ui, where, click, x, y))
        return true;
    struct search s = find_item(ui, where);
    if (s.rank && in_sight_of(&s.item) && !(click && s.item.disabled)) {
        *x = (float)s.item.shown.x + (float)s.item.shown.w / 2;
        *y = (float)s.item.shown.y + (float)s.item.shown.h / 2;
        if (!click || ui_widget_at(ui, (int)*x, (int)*y))
            return true;
    }
    fprintf(stderr, "swan: SWAN_SHOT_INPUT: %s says \"%s\"",
            click ? "nothing to click" : "nothing in sight", where);
    if (s.rank && !in_sight_of(&s.item)) {
        fprintf(stderr, "; ");
        say_place(&s.item, "is out of view,");
    } else if (s.rank && click && s.item.disabled) {
        fprintf(stderr, "; ");
        say_place(&s.item, "is disabled,");
    }
    fprintf(stderr, "; or give a place, such as 40,120\n");
    return false;
}

/* On "x,y", or on what has this text. */
static bool act_pointer(struct actor *a, const char *where, bool click) {
    sw_ui *ui = a->ui;
    float x, y;
    int end = 0;

    if ((sscanf(where, "%f ,%f%n", &x, &y, &end) != 2 || where[end]) &&
        !find_place(ui, where, click, &x, &y))
        return false;
    ui->pointer_inside = true;
    ui_move(ui, x, y);
    settle_input(a);
    if (!click)
        return true;
    if (!sw__scroll_press(ui)) {
        uint64_t id = ui_widget_at(ui, ui->pointer_x, ui->pointer_y);
        ui_press(ui, id);
        ui_point(ui, id, ui->pointer_x, ui->pointer_y, false);
        settle_input(a);
        a->ms += 1000; /* so that two aren't a double click */
        ui_release(ui, ui_widget_at(ui, ui->pointer_x, ui->pointer_y), a->ms);
    }
    ui->drag_view = 0;
    settle_input(a);
    return true;
}

/* What the user pauses for afterwards is done too, so the rules have to hold.
 */
bool shot_line(struct actor *a, const char *name, char *line) {
    char *what = strchr(line, ' ');
    bool ok;

    if (what)
        *what++ = 0;
    if (what && !strcmp(line, "type")) {
        ok = act_type(a, what);
    } else if (what && !strcmp(line, "key")) {
        ok = act_key(a, what);
    } else if (what && (!strcmp(line, "click") || !strcmp(line, "hover"))) {
        ok = act_pointer(a, what, *line == 'c');
    } else if (what && !strcmp(line, "wait")) {
        ok = act_wait(a, what);
    } else if (what && !strcmp(line, "sleep")) {
        ok = act_sleep(a, what);
    } else if (what && !strcmp(line, "tasks")) {
        ok = act_tasks(a, what);
    } else if (what && (!strcmp(line, "expect") || !strcmp(line, "enabled") ||
                        !strcmp(line, "absent"))) {
        ok = act_expect(a, name, line, what);
    } else {
        fprintf(stderr,
                "swan: SWAN_SHOT_INPUT: can't do \"%s\"; each line is type "
                "TEXT, key NAME, click WHERE, hover WHERE, wait SECONDS, tasks "
                "hold or tasks run\n",
                line);
        ok = false;
    }
    if (ok)
        settle_debounce(a);
    const char *broken = ok ? shot_broken(a) : NULL;
    if (broken)
        fprintf(stderr, "swan: %s: the app's rules: %s\n", name, broken);
    return ok && !broken;
}

/* For what is only called through shot_tools. In swan.c GCC guesses which
 * function that is, and calls it directly, so every app would link it. */
#if defined(__GNUC__) && !defined(__clang__)
#define SHOT_OPTIONAL __attribute__((noipa))
#else
#define SHOT_OPTIONAL
#endif

SHOT_OPTIONAL static bool act(sw_ui *ui, struct io_loop *loop, int ticks,
                              uint32_t *pixels, int width, int height,
                              const char *script) {
    struct actor actor = { ui, loop, ticks, pixels, width, height, 0, 0 };
    struct actor *a = &actor;
    bool ok = true;
    char *lines = strdup(script), *rest = lines, *line;
    char name[160] = "", *texts = NULL, *skip = NULL;
    int step = 0;

    if (!lines)
        return false;
    settle_input(a);
    while (ok && (line = strsep(&rest, "\n"))) {
        if (!*line)
            continue;
        if (!strcmp(line, "layout")) {
            ok = ui_report_overflow(ui) == 0;
            if (!ok && step)
                fprintf(stderr, "swan: that is after %s\n", name);
            continue;
        }
        if (!strncmp(line, "try ", 4) || !strncmp(line, "skip ", 5)) {
            char **list = *line == 't' ? &texts : &skip, *more;
            if (asprintf(&more, "%s%s\n", *list ? *list : "",
                         strchr(line, ' ') + 1) < 0)
                abort();
            free(*list);
            *list = more;
            continue;
        }
        if (!strncmp(line, "explore ", 8)) {
            ok = shot_explore(a, atof(line + 8), texts ? texts : "",
                              skip ? skip : "");
            continue;
        }
        /* By their flags. */
        snprintf(name, sizeof name, "step %d, --%s%s", ++step,
                 !strncmp(line, "enabled", 7) ? "expect-" : "", line);
        result_line("at", name);
        ok = shot_line(a, name, line);
    }
    free(lines);
    free(texts);
    free(skip);
    if (!ok)
        result_line("failed", "");
    return ok;
}
static void write_quoted(FILE *f, const char *text) {
    enum { MOST = 200 };
    const char *at = text;

    putc('"', f);
    while (*at && at - text < MOST) {
        const char *letter = at;
        utf8_next(&at);
        if (*letter == '\n')
            fputs("\\n", f);
        else if (*letter == '"' || *letter == '\\')
            fprintf(f, "\\%c", *letter);
        else
            fwrite(letter, 1, (size_t)(at - letter), f);
    }
    fputs(*at ? "...\"" : "\"", f);
}

/* 'item button "OK" disabled 8,40 64x32 form.c:12' */
static bool write_item(void *data, const struct ui_item *item) {
    const struct rect *box = &item->box, *shown = &item->shown;
    FILE *f = data;

    fprintf(f, "item %s ", item->role);
    write_quoted(f, item->text);
    if (*item->state)
        fprintf(f, " %s", item->state);
    if (item->disabled)
        fputs(" disabled", f);
    if (item->focused)
        fputs(" focused", f);
    if (!in_sight_of(item))
        fputs(" out-of-view", f);
    else if (shown->w < box->w || shown->h < box->h)
        fputs(" clipped", f);
    fprintf(f, " %d,%d %dx%d", box->x, box->y, box->w, box->h);
    if (item->site)
        fprintf(f, " %s", item->site);
    putc('\n', f);
    return false;
}

SHOT_OPTIONAL static void report(sw_ui *ui) {
    int warnings = ui_report_overflow(ui);
    FILE *f = result_open();

    if (!f)
        return;
    ui_items(ui, write_item, f);
    if (warnings)
        fputs("warned\n", f);
    fputs("done\n", f);
    fclose(f);
}

const struct shot_tools sw__shot_tools = { act, report };

bool sw__shot(sw_ui *ui, struct io_loop *loop, const char *path,
              const struct shot_tools *tools) {
    const char *input = getenv("SWAN_SHOT_INPUT");
    if (input && *input && !tools) {
        fprintf(stderr,
                "swan: SWAN_SHOT_INPUT needs a debug build, or swan agent\n");
        return false;
    }
    int scale = shot_option("SWAN_SHOT_SCALE", 8);
    int ticks = shot_option("SWAN_SHOT_TICKS", 10000);
    if (!scale || !ticks)
        return false;
    const sw_app *app = ui->app;
    io_stop_clock(io_now());
    for (int i = 0; i < ticks; i++)
        io_tick(loop);

    const char *text = getenv("SWAN_SHOT_TIME");
    if (text && *text) {
        char *end;
        double seconds = strtod(text, &end);
        if (*end || !(seconds >= 0 && seconds <= 3600)) {
            fprintf(stderr,
                    "swan: SWAN_SHOT_TIME must be from 0 to 3600 seconds\n");
            return false;
        }
        ui->time = (float)seconds;
        int rate = app->steps_per_second ? app->steps_per_second : 60;
        for (int i = 0; app->step && i < (int)(seconds * rate + 0.5); i++)
            if (!app->step(app->state))
                break;
    }

    const char *size = getenv("SWAN_SHOT_SIZE");
    if (size && *size) {
        int end = 0;
        if (sscanf(size, "%5dx%5d%n", &ui->width, &ui->height, &end) != 2 ||
            size[end] || ui->width < 1 || ui->height < 1) {
            fprintf(stderr, "swan: SWAN_SHOT_SIZE must be a width and a "
                            "height, such as 760x440\n");
            return false;
        }
    }
    ui_set_scale(ui, 120 * scale);
    sw__fit(ui);
    if (ui->width > 16384 / scale || ui->height > 16384 / scale) {
        fprintf(stderr, "swan: screenshot exceeds 16384 pixels per side\n");
        return false;
    }
    int w = ui->width * scale, h = ui->height * scale;
    uint32_t *pixels = malloc((size_t)w * h * sizeof *pixels);
    unsigned char *row = malloc(6 + 4 * w);
    bool ok = false;
    if (pixels && row && input && *input &&
        !tools->act(ui, loop, ticks, pixels, w, h, input)) {
        free(row);
        free(pixels);
        return false;
    }
    if (pixels && row) {
        run_tasks(loop, ticks);
        ui_render_settled(ui, pixels, w, h, NULL);
        if (tools)
            tools->report(ui);
        FILE *f = fopen(path, "wb");
        if (f) {
            /* A deflate block has no room for 16384 with alpha. */
            bool alpha = ui_see_through(ui) && w < 16384;
            ok = shot_png(f, pixels, w, h, alpha ? 4 : 3, row);
            if (fclose(f) != 0)
                ok = false;
        }
    }
    if (!ok)
        fprintf(stderr, "swan: cannot write %s: %s\n", path, strerror(errno));
    free(row);
    free(pixels);
    return ok;
}
