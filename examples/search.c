/* Type immediately to filter the towns. Press Enter to pick the first
 * match, or click a result. */
#include "swan.h"
#include <ctype.h>

struct search {
    char query[80];
    const char *picked;
};

static bool matches(const char *name, const char *query) {
    for (; *name; name++) {
        int i = 0;
        while (query[i] && tolower((unsigned char)query[i]) ==
                               tolower((unsigned char)name[i]))
            i++;
        if (!query[i])
            return true;
    }
    return false;
}

static void draw(sw_ui *ui, void *data) {
    static const char *const places[] = { "Banff",    "Calgary", "Canmore",
                                          "Edmonton", "Jasper",  "Red Deer" };
    struct search *s = data;
    sw_div(ui, sw_s.flex_row, sw_s.items.center) {
        sw_label(ui, "Find a town", sw_s.text.lg, sw_s.font.bold);
        sw_spacer(ui);
        if (s->query[0] && sw_btn(ui, "Clear", sw_s.sm, sw_s.ghost)) {
            s->query[0] = 0;
            s->picked = NULL;
        }
    }
    if (sw_input(ui, s->query, sizeof s->query, sw_s.w_full, sw_s.autofocus))
        s->picked = NULL;
    bool enter = sw_input_submitted(ui);
    int found = 0;
    for (size_t i = 0; i < sizeof places / sizeof places[0]; i++) {
        if (!matches(places[i], s->query))
            continue;
        sw_key(ui, i) {
            if (sw_btn(ui, places[i], sw_s.sm, sw_s.text.left,
                       sw_s.bg.base_200) ||
                (enter && !found))
                s->picked = places[i];
        }
        found++;
    }
    sw_label(ui,
             !found      ? "No matches"
             : s->picked ? s->picked
                         : "Enter picks the first match",
             s->picked ? sw_s.text.primary : sw_s.text.muted);
}

int main(void) {
    struct search state = { 0 };
    sw_app app = {
        .name = "search",
        .width = 360,
        .height = 310,
        .state = &state,
        .draw = draw,
    };
    return sw_run(&app);
}
