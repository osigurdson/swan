/* A cafe dashboard. The header adds sample orders. The sidebar filters
 * the queue. Each row advances one order until it leaves the queue. */
#include "swan.h"
#include <stdio.h>

enum stage { NEW, BREWING, READY, STAGES };
static const char *const labels[] = { "New", "Brewing", "Ready" };
static const char *const actions[] = { "Start", "Mark ready", "Serve" };
static const sw_color colors[] = { SW_INFO, SW_WARNING, SW_SUCCESS };

struct order {
    unsigned number;
    const char *drink;
    enum stage stage;
};

enum { CAPACITY = 32 };
struct cafe {
    struct order orders[CAPACITY];
    int count;
    unsigned next, served;
    unsigned view; /* reset scrolling on a new filter or order */
    int filter;    /* -1 shows every open order */
};

static void add_order(struct cafe *cafe, enum stage stage) {
    static const char *const menu[] = { "Flat white", "Espresso",  "Iced latte",
                                        "Cappuccino", "Americano", "Mocha",
                                        "Chai latte", "Cold brew" };
    unsigned n = cafe->next++;
    cafe->orders[cafe->count++] =
        (struct order){ .number = n,
                        .drink = menu[n % (sizeof menu / sizeof *menu)],
                        .stage = stage };
}

static void header(sw_ui *ui, struct cafe *cafe) {
    sw_div(ui, sw_s.flex_row, sw_s.px(3), sw_s.py(2), sw_s.items.center,
           sw_s.bg.base_200, sw_s.rounded.lg) {
        sw_label(ui, "Parkside Coffee", sw_s.text.xl, sw_s.font.bold);
        sw_spacer(ui);
        if (sw_btn(ui, "+ Add sample order", sw_s.primary,
                   sw_s.disabled(cafe->count == CAPACITY))) {
            add_order(cafe, NEW);
            cafe->filter = -1;
            cafe->view++;
        }
    }
}

static void sidebar(sw_ui *ui, struct cafe *cafe) {
    int counts[STAGES] = { 0 };
    for (int i = 0; i < cafe->count; i++)
        counts[cafe->orders[i].stage]++;

    sw_div(ui, sw_s.w(38), sw_s.p(2), sw_s.gap(1), sw_s.bg.base_200,
           sw_s.rounded.lg) {
        sw_label(ui, "Orders", sw_s.p(2), sw_s.font.bold);
        for (int i = -1; i < STAGES; i++) {
            char text[32];
            snprintf(text, sizeof text, "%-8s %2d", i < 0 ? "All" : labels[i],
                     i < 0 ? cafe->count : counts[i]);
            if (sw_btn(ui, text, sw_s.text.left,
                       cafe->filter == i ? sw_s.primary : sw_s.ghost)) {
                cafe->filter = i;
                cafe->view++;
            }
        }
    }
}

static bool order_row(sw_ui *ui, const struct order *order) {
    char number[24];
    snprintf(number, sizeof number, "#%u", order->number);
    enum stage stage = order->stage;
    bool clicked = false;
    sw_div(ui, sw_s.flex_row, sw_s.items.center, sw_s.px(3), sw_s.py(2),
           sw_s.bg.base_200, sw_s.rounded.lg) {
        sw_label(ui, number, sw_s.text.muted);
        sw_label(ui, order->drink, sw_s.font.bold);
        sw_spacer(ui);
        sw_label(ui, labels[stage], sw_s.text_color(colors[stage]));
        clicked = sw_btn(ui, actions[stage], sw_s.sm, sw_s.w(26), sw_s.outline);
    }
    return clicked;
}

/* Keep each button attached to its ticket when rows move. Changing the
 * filter gives the list a fresh scroll position. */
static void queue(sw_ui *ui, struct cafe *cafe) {
    int selected = -1;
    bool empty = true;
    sw_key(ui, cafe->view) {
        sw_div(ui, sw_s.flex_1, sw_s.overflow_y_auto) {
            for (int i = cafe->count - 1; i >= 0; i--) {
                const struct order *order = &cafe->orders[i];
                if (cafe->filter >= 0 && cafe->filter != (int)order->stage)
                    continue;
                empty = false;
                sw_key(ui, order->number) {
                    if (order_row(ui, order))
                        selected = i;
                }
            }
            if (empty)
                sw_label(ui, "No orders in this view", sw_s.p(4),
                         sw_s.text.center, sw_s.text.muted);
        }
    }
    if (selected < 0)
        return;
    if (cafe->orders[selected].stage != READY) {
        cafe->orders[selected].stage++;
        return;
    }
    for (int i = selected + 1; i < cafe->count; i++)
        cafe->orders[i - 1] = cafe->orders[i];
    cafe->count--;
    cafe->served++;
}

static void footer(sw_ui *ui, const struct cafe *cafe) {
    char status[64];
    snprintf(status, sizeof status, "%d open  /  %u served", cafe->count,
             cafe->served);
    sw_div(ui, sw_s.flex_row, sw_s.px(2), sw_s.items.center) {
        sw_label(ui, status, sw_s.text.muted);
        sw_spacer(ui);
        sw_label(ui, "Theme", sw_s.text.muted, sw_s.text.xs);
        if (sw_btn(ui, sw_theme_name(ui), sw_s.sm, sw_s.ghost))
            sw_next_theme(ui);
    }
}

static void draw(sw_ui *ui, void *data) {
    struct cafe *cafe = data;
    header(ui, cafe);
    sw_div(ui, sw_s.flex_row, sw_s.flex_1) {
        sidebar(ui, cafe);
        queue(ui, cafe);
    }
    footer(ui, cafe);
}

int main(void) {
    struct cafe cafe = { .next = 104, .filter = -1 };
    add_order(&cafe, READY);
    add_order(&cafe, READY);
    add_order(&cafe, BREWING);
    add_order(&cafe, BREWING);
    add_order(&cafe, NEW);
    add_order(&cafe, NEW);
    return sw_run(&(sw_app){
        .name = "dashboard",
        .width = 640,
        .height = 384,
        .state = &cafe,
        .draw = draw,
    });
}
