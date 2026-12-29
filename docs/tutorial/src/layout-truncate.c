/* Long names that give way, so the sizes after them stay in line. */
#include "swan.h"

static void file(sw_ui *ui, const char *name, const char *size) {
    sw_div(ui, sw_s.flex_row, sw_s.items.center) {
        sw_label(ui, name, sw_s.flex_1, sw_s.truncate);
        sw_label(ui, size, sw_s.text.muted);
    }
}

static void draw(sw_ui *ui, void *state) {
    (void)state;

    file(ui, "notes.txt", "4 KB");
    file(ui, "holiday-photos-from-lisbon.zip", "2 GB");
}

int main(void) {
    sw_app app = {
        .name = "layout-truncate",
        .width = 240,
        .height = 64,
        .draw = draw,
    };

    return sw_run(&app);
}
