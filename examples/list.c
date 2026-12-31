/* A list that changes: add with Enter, tick, remove and filter. It scrolls
 * between a header and a footer that stay. */
#include "swan.h"
#include <stdio.h>
#include <string.h>

enum { MOST = 100, ALL = 0, OPEN, DONE };

struct task {
    int id; /* stays the same when others are removed */
    char title[80];
    bool done;
};

struct list {
    struct task tasks[MOST];
    int count, next_id, show;
    char title[80]; /* of the next one */
};

static void add_task(struct list *l, const char *title) {
    if (l->count == MOST || !title[strspn(title, " ")])
        return;
    struct task *t = &l->tasks[l->count++];
    *t = (struct task){ .id = ++l->next_id };
    snprintf(t->title, sizeof t->title, "%s", title);
}

static void remove_task(struct list *l, int i) {
    l->count--;
    memmove(&l->tasks[i], &l->tasks[i + 1],
            sizeof *l->tasks * (size_t)(l->count - i));
}

/* Returns true to remove it. */
static bool draw_task(sw_ui *ui, struct task *t) {
    bool gone = false;

    sw_div(ui, sw_s.flex_row, sw_s.items.center, sw_s.bg.base_200,
           sw_s.rounded.md, sw_s.px(3), sw_s.py(1)) {
        sw_checkbox(ui, "", &t->done);
        sw_label(ui, t->title, sw_s.flex_1, sw_s.truncate,
                 t->done ? sw_s.text.muted : sw_s.text.base_content);
        gone = sw_btn(ui, "Remove", sw_s.sm, sw_s.ghost);
    }
    return gone;
}

static void draw(sw_ui *ui, void *data) {
    static const char *const names[] = { "All", "Open", "Done" };
    struct list *l = data;
    int open = 0, shown = 0, gone = -1;
    char left[32];

    sw_div(ui, sw_s.flex_row, sw_s.items.center) {
        sw_input(ui, l->title, sizeof l->title, sw_s.flex_1, sw_s.autofocus);
        bool enter = sw_input_submitted(ui);
        if (sw_btn(ui, "Add", sw_s.primary) || enter) {
            add_task(l, l->title);
            l->title[0] = 0;
        }
    }
    sw_tabs(ui, names, 3, &l->show);

    sw_div(ui, sw_s.flex_1, sw_s.overflow_y_auto, sw_s.gap(1)) {
        for (int i = 0; i < l->count; i++) {
            struct task *t = &l->tasks[i];
            if (l->show != ALL && t->done != (l->show == DONE))
                continue;
            shown++;
            /* So that each row keeps its own state when others go. */
            sw_key(ui, t->id) {
                if (draw_task(ui, t))
                    gone = i;
            }
        }
        if (!shown)
            sw_label(ui, l->count ? "Nothing here" : "Add the first task",
                     sw_s.text.muted, sw_s.text.center, sw_s.p(6));
    }
    /* Not in the loop, which is still going through them. */
    if (gone >= 0)
        remove_task(l, gone);

    for (int i = 0; i < l->count; i++)
        open += !l->tasks[i].done;
    snprintf(left, sizeof left, "%d open", open);
    sw_label(ui, left, sw_s.text.muted);
}

int main(void) {
    static struct list list;

    add_task(&list, "Water the plants");
    add_task(&list, "Call the dentist");
    add_task(&list, "Return the library books");
    list.tasks[0].done = true;
    return sw_run(&(sw_app){ .name = "list",
                             .width = 360,
                             .height = 380,
                             .max_width = 640,
                             .state = &list,
                             .draw = draw });
}
