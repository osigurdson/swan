/* Search a hundred million file names as you type, with a Cancel button. Four
 * threads look through a piece each, so the window never waits for them. */
#include "swan.h"
#include <stdio.h>
#include <string.h>

enum { TOTAL = 100000000, PIECE = 250000, THREADS = 4, SHOWN = 8, NAME = 48 };

/* Stands in for an index on the disk. */
static void file_name(int i, char name[NAME]) {
    static const char *const words[] = { "swan",  "river", "canvas", "paper",
                                         "north", "amber", "signal", "cedar" };
    static const char *const ends[] = { "txt", "png", "c", "md", "wav" };
    snprintf(name, NAME, "%s/%s-%08d.%s", words[i % 8], words[i / 8 % 8], i,
             ends[i % 5]);
}

/* What one thread is looking through, and what it found. */
struct piece {
    const char *query;
    int from, found[SHOWN], count, matches;
};

/* One run of the search. */
struct search {
    char query[64];
    int next, scanned;
    struct piece pieces[THREADS];
};

/* What the window shows. */
struct panel {
    char query[64], searched[64];
    int found[SHOWN], count, matches, scanned;
};

/* On another thread: it uses only its piece. */
static void scan(sw_work *work, void *data) {
    struct piece *p = data;
    char name[NAME];

    p->count = p->matches = 0;
    for (int i = p->from; i < p->from + PIECE; i++) {
        if (i % 1000 == 0 && sw_work_cancelled(work))
            return;
        file_name(i, name);
        if (!strstr(name, p->query))
            continue;
        p->matches++;
        if (p->count < SHOWN)
            p->found[p->count++] = i;
    }
}

static bool scanned(sw_io *io, void *state, void *data);

static void scan_next(sw_io *io, struct search *s, struct piece *p) {
    if (s->next == TOTAL)
        return;
    p->query = s->query;
    p->from = s->next;
    s->next += PIECE;
    if (!sw_io_work(io, scan, p, scanned))
        sw_task_fail(io, "Couldn't start a thread");
}

/* Back on the window's thread: tell it, and give this piece more to do. */
static bool scanned(sw_io *io, void *state, void *data) {
    struct search *s = state;

    s->scanned += PIECE;
    sw_task_notify(io, data);
    if (s->scanned == TOTAL)
        sw_task_done(io);
    else
        scan_next(io, s, data);
    return true;
}

/* Pieces can finish in any order, so keep the first names of all. */
static void updated(void *data, const void *event) {
    struct panel *p = data;
    const struct piece *piece = event;

    p->scanned += PIECE;
    p->matches += piece->matches;
    for (int i = 0; i < piece->count; i++) {
        int at = p->count;
        while (at > 0 && p->found[at - 1] > piece->found[i])
            at--;
        if (at == SHOWN)
            break;
        if (p->count < SHOWN)
            p->count++;
        memmove(&p->found[at + 1], &p->found[at],
                (size_t)(p->count - at - 1) * sizeof p->found[0]);
        p->found[at] = piece->found[i];
    }
}

static void search(sw_io *io, void *state, void *data) {
    struct search *s = state;
    struct panel *p = data;

    sw_task_on_notify(io, updated);
    /* A copy: the field can change while the search goes on. */
    snprintf(s->query, sizeof s->query, "%s", p->query);
    for (int i = 0; i < THREADS; i++)
        scan_next(io, s, &s->pieces[i]);
}

static void draw(sw_ui *ui, void *data) {
    (void)data;
    struct panel *p = sw_state(ui, struct panel);
    sw_task *task = sw_task(ui);
    char text[128];

    if (sw_input(ui, p->query, sizeof p->query, sw_s.w_full, sw_s.autofocus,
                 sw_s.debounce(300))) {
        p->count = p->matches = p->scanned = 0;
        snprintf(p->searched, sizeof p->searched, "%s", p->query);
        if (p->query[0])
            sw_task_run(task, struct search, search, p);
        else
            sw_task_reset(task);
    }

    if (!p->searched[0]) {
        sw_label(ui, "Try swan, river-000012 or .wav", sw_s.text.muted);
        return;
    }
    sw_div(ui, sw_s.flex_row, sw_s.items.center, sw_s.h(8)) {
        snprintf(text, sizeof text, "%d for %s", p->matches, p->searched);
        sw_label(ui, text, sw_s.font.bold);
        sw_spacer(ui);
        if (task->status == SW_TASK_RUNNING) {
            sw_progress(ui, 100.0f * (float)p->scanned / TOTAL, sw_s.w(24));
            if (sw_btn(ui, "Cancel", sw_s.sm))
                sw_task_cancel(task);
        } else if (task->status == SW_TASK_CANCELLED) {
            sw_label(ui, "Cancelled", sw_s.text.muted);
        } else if (task->status == SW_TASK_ERROR) {
            sw_label(ui, task->error, sw_s.text.error);
        }
    }
    for (int i = 0; i < p->count; i++) {
        file_name(p->found[i], text);
        sw_label(ui, text);
    }
}

int main(void) {
    return sw_run(&(sw_app){
        .name = "find",
        .width = 420,
        .height = 340,
        .draw = draw,
    });
}
