/* Renders the watch host's build-error card over the last good app, for the
 * book. It includes the real host, so draw_error and sw_backdrop are the
 * code that runs in swan run --watch. Build it with -DSWAN_BACKDROP. */
#define main hot_main
#include "../../cli/templates/hot-host.c"
#undef main

/* The compiler's first error for hello-error.c, which the book shows beside
 * this figure. That file must not compile, so it isn't in src/. */
static char message[] =
    "!helloswan.c:15:19: error: incompatible types when initializing "
    "type 'float' using type 'char *'";

static void base(sw_ui *ui, void *data) {
    (void)data;
    sw_div(ui, sw_s.items.start) {
        sw_label(ui, "Hello, watch mode!");
        sw_btn(ui, "Clicked 0");
    }
}

static void draw(sw_ui *ui, void *data) {
    (void)data;
    sw_backdrop(ui, base, NULL);
    draw_error(ui, message + 1);
}

int main(void) {
    sw_app app = {
        .width = 240,
        .height = 160,
        .draw = draw,
    };
    return sw_run(&app);
}
