/* Search ten million file names as you type, with a Cancel button. The
 * search has a thread of its own, so the window never waits for it. */
#include "swan.h"
#include <stdio.h>
#include <string.h>

enum { TOTAL = 10000000, STEP = TOTAL / 100, SHOWN = 8, NAME = 48 };

/* Stands in for an index on the disk. */
static void file_name(int i, char name[NAME]) {
    static const char *const words[] = { "swan",  "river", "canvas", "paper",
                                         "north", "amber", "signal", "cedar" };
    static const char *const ends[] = { "txt", "png", "c", "md", "wav" };
    snprintf(name, NAME, "%s/%s-%08d.%s", words[i % 8], words[i / 8 % 8], i,
             ends[i % 5]);
}

/* The first names found so far, and how many there are. */
struct result {
    int found[SHOWN], count, matches, scanned;
};

/* One search. */
struct search {
    char query[64];
    struct result result;
};

/* What is typed. It stays when a new search starts. */
struct field {
    char text[64];
};

/* On another thread. It sends a copy of what it has, at each percent. */
static void scan(sw_work *work, void *data) {
    const char *query = data;
    struct result r = { 0 };
    char name[NAME];

    for (int i = 0; i < TOTAL; i++) {
        file_name(i, name);
        if (strstr(name, query)) {
            r.matches++;
            if (r.count < SHOWN)
                r.found[r.count++] = i;
        }
        r.scanned = i + 1;
        if (r.scanned % STEP == 0) {
            if (sw_work_cancelled(work))
                return;
            sw_work_notify(work, &r);
        }
    }
}

/* Back on the window's thread, with the copy. */
static void updated(void *state, const void *event) {
    struct search *s = state;
    s->result = *(const struct result *)event;
}

/* And when scan has returned. */
static bool scanned(sw_io *io, void *state, void *data) {
    (void)state;
    (void)data;
    sw_task_done(io);
    return true;
}

/* The task starts here. data is the text to look for. */
static void search(sw_io *io, void *state, void *data) {
    struct search *s = state;

    /* A copy, as the field can change while the search goes on. */
    snprintf(s->query, sizeof s->query, "%s", (const char *)data);
    sw_task_on_notify(io, updated);
    sw_io_work(io, scan, s->query, scanned);
}

static void draw(sw_ui *ui, void *data) {
    (void)data;
    struct field *field = sw_state(ui, struct field);
    sw_task *task = sw_task(ui, struct search);
    const struct search *s = task->state;
    const struct result *r = &s->result;
    char text[128];

    if (sw_input(ui, field->text, sizeof field->text, sw_s.w_full,
                 sw_s.autofocus, sw_s.debounce(300))) {
        if (field->text[0])
            sw_task_run(task, search, field->text);
        else
            sw_task_reset(task);
    }

    if (task->status == SW_TASK_IDLE) {
        sw_label(ui, "Try swan, river-000012 or .wav", sw_s.text.muted);
        return;
    }
    sw_div(ui, sw_s.flex_row, sw_s.items.center, sw_s.h(8)) {
        snprintf(text, sizeof text, "%d for %s", r->matches, s->query);
        sw_label(ui, text, sw_s.font.bold);
        sw_spacer(ui);
        if (task->status == SW_TASK_RUNNING) {
            sw_progress(ui, 100.0f * (float)r->scanned / TOTAL, sw_s.w(24));
            if (sw_btn(ui, "Cancel", sw_s.sm))
                sw_task_cancel(task);
        } else if (task->status == SW_TASK_CANCELLED) {
            sw_label(ui, "Cancelled", sw_s.text.muted);
        } else if (task->status == SW_TASK_ERROR) {
            sw_label(ui, task->error, sw_s.text.error);
        }
    }
    for (int i = 0; i < r->count; i++) {
        file_name(r->found[i], text);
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
