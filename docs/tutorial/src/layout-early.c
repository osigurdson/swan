/* Leaving a row early: close it first, or the close is skipped. */
#include "swan.h"
#include <stdbool.h>
#include <stdio.h>

struct inbox {
    int unread;
    bool empty;
};

static void draw(sw_ui *ui, void *data) {
    struct inbox *box = data;
    char text[32];

    sw_div(ui, sw_s.flex_row, sw_s.items.center, sw_s.bg.base_200, sw_s.p(1),
           sw_s.rounded.md) {
        sw_label(ui, "Inbox", sw_s.font.bold);
        if (box->empty) {
            sw_div_end(ui);
            return;
        }
        sw_spacer(ui);
        snprintf(text, sizeof text, "%d unread", box->unread);
        sw_label(ui, text, sw_s.text.muted);
    }
}

int main(void) {
    struct inbox box = { .unread = 3, .empty = true };
    sw_app app = {
        .name = "layout-early",
        .width = 320,
        .height = 80,
        .state = &box,
        .draw = draw,
    };

    return sw_run(&app);
}
