/* Renders the watch host's build-error card over the last good app, for the
 * book. It includes the real host, so draw_error and swan_backdrop are the
 * code that runs in swan run --watch. Build it with -DSWAN_BACKDROP. */
#define main hot_main
#include "../../cli/templates/hot-host.c"
#undef main

/* The compiler's first error for a float initialised from a string. */
static char message[] =
	"!helloswan.c:17:27: error: incompatible types when initializing "
	"type 'float' using type 'char *'";

static void base(struct swan_ui *ui, void *data)
{
	(void)data;
	swan_col(ui, SWAN_W_FULL, SWAN_H_FULL, SWAN_CENTER) {
		swan_label(ui, "Hello, Swan!");
		swan_button(ui, "Clicked 0");
	}
}

static void draw(struct swan_ui *ui, void *data)
{
	(void)data;
	swan_backdrop(ui, base, NULL);
	draw_error(ui, message + 1);
}

int main(void)
{
	struct swan_app app = {
		.width = 400,
		.height = 160,
		.draw = draw,
	};
	return swan_run(&app);
}
