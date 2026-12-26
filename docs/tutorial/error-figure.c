/* Renders the watch host's build-error card over the last good app, for the
 * book. It includes the real host, so draw_error and sw_backdrop are the
 * code that runs in swan run --watch. Build it with -DSWAN_BACKDROP. */
#define main hot_main
#include "../../cli/templates/hot-host.c"
#undef main

/* The compiler's first error for a float initialised from a string. */
static char message[] =
	"!helloswan.c:17:27: error: incompatible types when initializing "
	"type 'float' using type 'char *'";

static void base(sw_ui *ui, void *data)
{
	(void)data;
	sw_div(ui, sw_s.w_full, sw_s.h_full, sw_s.items.center,
	       sw_s.justify.center) {
		sw_label(ui, "Hello, Swan!");
		sw_btn(ui, "Clicked 0");
	}
}

static void draw(sw_ui *ui, void *data)
{
	(void)data;
	sw_backdrop(ui, base, NULL);
	draw_error(ui, message + 1);
}

int main(void)
{
	sw_app app = {
		.width = 400,
		.height = 160,
		.draw = draw,
	};
	return sw_run(&app);
}
