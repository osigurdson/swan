/* Search twenty million file names as you type, with a Cancel button. A sw_task
 * looks through a few at a time, so that the window never waits for it. */
#include "swan.h"
#include <stdio.h>
#include <string.h>

enum { TOTAL = 20000000, BATCH = 2000, SHOWN = 8, NAME = 48 };

/* Stands in for an index on the disk. */
static void file_name(int i, char name[NAME]) {
    static const char *const words[] = { "swan",  "river", "canvas", "paper",
                                         "north", "amber", "signal", "cedar" };
    static const char *const ends[] = { "txt", "png", "c", "md", "wav" };
    snprintf(name, NAME, "%s/%s-%08d.%s", words[i % 8], words[i / 8 % 8], i,
             ends[i % 5]);
}

/* One run of the search, from the first name to the last. */
struct search {
    char query[64];
    int next;
};

/* What a batch found. */
struct update {
    int found[SHOWN], count, matches, scanned;
};

/* What the window shows. */
struct panel {
    char query[64], searched[64];
    int found[SHOWN], count, matches, scanned;
};

static bool search_next(sw_io *io, void *data) {
    struct search *s = data;
    struct update u = { 0 };
    char name[NAME];

    for (int i = 0; i < BATCH && s->next < TOTAL; i++, s->next++) {
        file_name(s->next, name);
        if (!strstr(name, s->query))
            continue;
        u.matches++;
        if (u.count < SHOWN)
            u.found[u.count++] = s->next;
    }
    u.scanned = s->next;
    sw_task_notify(io, &u);

    if (s->next == TOTAL)
        sw_task_done(io);
    else if (!sw_io_defer(io, search_next))
        sw_task_fail(io, "Couldn't continue the search");
    return true;
}

static void updated(void *data, const void *event) {
    struct panel *p = data;
    const struct update *u = event;

    p->scanned = u->scanned;
    p->matches += u->matches;
    for (int i = 0; i < u->count && p->count < SHOWN; i++)
        p->found[p->count++] = u->found[i];
}

static void search_files(sw_task *task, struct panel *p) {
    p->count = p->matches = p->scanned = 0;
    snprintf(p->searched, sizeof p->searched, "%s", p->query);
    if (!p->query[0]) {
        sw_task_reset(task);
        return;
    }
    sw_io *io = sw_task_start(task, struct search, updated, p);
    struct search *s = sw_io_state(io);
    /* A copy: the field can change while the search goes on. */
    snprintf(s->query, sizeof s->query, "%s", p->query);
    if (!sw_io_defer(io, search_next))
        sw_task_fail(io, "Couldn't start the search");
}

static void draw(sw_ui *ui, void *data) {
    (void)data;
    struct panel *p = sw_state(ui, struct panel);
    sw_task *task = sw_task(ui);
    char text[128];

    if (sw_input(ui, p->query, sizeof p->query, sw_s.w_full, sw_s.autofocus,
                 sw_s.debounce(300)))
        search_files(task, p);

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
