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

/* One search: what to look for, the first names found, and how many there are.
 */
struct search {
    char query[64];
    int found[SHOWN], count, matches, scanned;
};

/* What is typed. It stays when a new search starts. */
struct field {
    char text[64];
};

/* On another thread, with a copy of the struct. */
static void scan(sw_thread *thread, void *state) {
    struct search *s = state;
    char name[NAME];

    for (int i = 0; i < TOTAL; i++) {
        file_name(i, name);
        if (strstr(name, s->query)) {
            s->matches++;
            if (s->count < SHOWN)
                s->found[s->count++] = i;
        }
        s->scanned = i + 1;
        if (s->scanned % STEP == 0) {
            if (sw_thread_cancelled(thread))
                return;
            sw_thread_show(thread); /* draw gets what is found so far */
        }
    }
}

static void draw(sw_ui *ui, void *data) {
    (void)data;
    struct field *field = sw_state(ui, struct field);
    sw_task *task = sw_task(ui, struct search);
    const struct search *s = task->state;
    char text[128];

    if (sw_input(ui, field->text, sizeof field->text, sw_s.w_full,
                 sw_s.autofocus, sw_s.debounce(300))) {
        struct search next = { 0 };
        snprintf(next.query, sizeof next.query, "%s", field->text);
        if (next.query[0])
            sw_task_run_thread(task, scan, &next);
        else
            sw_task_reset(task);
    }

    if (task->status == SW_TASK_IDLE) {
        sw_label(ui, "Try swan, river-000012 or .wav", sw_s.text.muted);
        return;
    }
    sw_div(ui, sw_s.flex_row, sw_s.items.center, sw_s.h(8)) {
        snprintf(text, sizeof text, "%d for %s", s->matches, s->query);
        sw_label(ui, text, sw_s.font.bold);
        sw_spacer(ui);
        if (task->status == SW_TASK_RUNNING) {
            sw_progress(ui, 100.0f * (float)s->scanned / TOTAL, sw_s.w(24));
            if (sw_btn(ui, "Cancel", sw_s.sm))
                sw_task_cancel(task);
        } else if (task->status == SW_TASK_CANCELLED) {
            sw_label(ui, "Cancelled", sw_s.text.muted);
        } else if (task->status == SW_TASK_ERROR) {
            sw_label(ui, task->error, sw_s.text.error);
        }
    }
    for (int i = 0; i < s->count; i++) {
        file_name(s->found[i], text);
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
