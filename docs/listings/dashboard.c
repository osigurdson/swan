/* An app layout: header, side panel, content and footer.
 *
 *   +------------------------------------------+
 *   | header                                    |
 *   +----------+-------------------------------+
 *   | sidebar  | content                        |
 *   |          |                                |
 *   +----------+-------------------------------+
 *   | footer                                    |
 *   +------------------------------------------+
 */
#include "swan.h"
#include <stdio.h>

enum page { OVERVIEW, SETTINGS, ABOUT, PAGES };

static const char *const page_names[PAGES] = { "Overview", "Settings",
                                               "About" };

struct app {
    enum page page;
    bool notifications;
    bool dark;
    int saves;
};

/* A small card with a name and a big number. */
static void stat(sw_ui *ui, const char *name, const char *value) {
    sw_div(ui, sw_s.flex_1, sw_s.p(3), sw_s.gap(1), sw_s.bg.base_200,
           sw_s.rounded.lg) {
        sw_label(ui, name, sw_s.text.muted, sw_s.text.xs);
        sw_label(ui, value, sw_s.text.lg, sw_s.font.bold);
    }
}

/* A settings line: a name on the left, an on/off button on the right. */
static bool setting(sw_ui *ui, const char *name, bool on) {
    bool clicked = false;

    sw_div(ui, sw_s.flex_row, sw_s.p(3), sw_s.items.center,
           sw_s.justify.between, sw_s.bg.base_200, sw_s.rounded.lg) {
        sw_label(ui, name);
        clicked = sw_btn(ui, on ? "On" : "Off", sw_s.sm,
                         on ? sw_s.bg.success : sw_s.bg.neutral);
    }
    return clicked;
}

static void header(sw_ui *ui, struct app *app) {
    sw_div(ui, sw_s.flex_row, sw_s.px(3), sw_s.py(2), sw_s.items.center,
           sw_s.bg.base_200, sw_s.rounded.lg) {
        sw_label(ui, "Dashboard", sw_s.text.lg, sw_s.font.bold);
        sw_spacer(ui);
        if (sw_btn(ui, "Save", sw_s.primary, sw_s.sm)) {
            app->saves++;
        }
    }
}

static void sidebar(sw_ui *ui, struct app *app) {
    sw_div(ui, sw_s.w(35), sw_s.p(2), sw_s.gap(1), sw_s.bg.base_200,
           sw_s.rounded.lg) {
        for (int i = 0; i < PAGES; i++) {
            bool active = app->page == (enum page)i;
            if (sw_btn(ui, page_names[i], active ? sw_s.primary : sw_s.ghost)) {
                app->page = (enum page)i;
            }
        }
    }
}

static void content(sw_ui *ui, struct app *app) {
    sw_div(ui, sw_s.flex_1, sw_s.p(2), sw_s.gap(3)) {
        sw_label(ui, page_names[app->page], sw_s.text._2xl, sw_s.font.bold);

        switch (app->page) {
        case OVERVIEW: {
            char saves[16];
            snprintf(saves, sizeof saves, "%d", app->saves);
            sw_div(ui, sw_s.flex_row) {
                stat(ui, "Uptime", "3d 4h");
                stat(ui, "Load", "0.42");
                stat(ui, "Saves", saves);
            }
            sw_label(ui, "Disk", sw_s.text.muted);
            sw_progress(ui, 64, sw_s.w_full);
            sw_label(ui, "Memory", sw_s.text.muted);
            sw_progress(ui, 91, sw_s.w_full, sw_s.bg.warning);
            break;
        }
        case SETTINGS:
            if (setting(ui, "Notifications", app->notifications)) {
                app->notifications = !app->notifications;
            }
            if (setting(ui, "Dark mode", app->dark)) {
                app->dark = !app->dark;
            }
            break;
        case ABOUT:
            sw_label(ui, "A swan layout example.");
            sw_label(ui, "Header, side panel, content, footer.",
                     sw_s.text.muted);
            break;
        default:
            break;
        }
    }
}

static void footer(sw_ui *ui, struct app *app) {
    char status[32];

    snprintf(status, sizeof status, "%d saved", app->saves);
    sw_div(ui, sw_s.flex_row, sw_s.px(3), sw_s.items.center) {
        sw_label(ui, status, sw_s.text.muted, sw_s.text.xs);
        sw_spacer(ui);
        sw_label(ui, "v0.1", sw_s.text.muted, sw_s.text.xs);
    }
}

static void draw(sw_ui *ui, void *data) {
    struct app *app = data;

    header(ui, app);
    sw_div(ui, sw_s.flex_row, sw_s.grow(1)) { /* fills the height between */
        sidebar(ui, app);
        content(ui, app);
    }
    footer(ui, app);
}

int main(void) {
    struct app app = { .page = OVERVIEW, .notifications = true };
    sw_app swan = {
        .name = "dashboard",
        .width = 640,
        .height = 400,
        .state = &app,
        .draw = draw,
    };

    return sw_run(&swan);
}
