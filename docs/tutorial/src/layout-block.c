/* Two labels side by side, with a gap of 4 px between them. */
#include "swan.h"

static void draw(sw_ui *ui, void *state)
{
	(void)state;

	sw_div(ui, sw_s.flex_row, sw_s.gap(1)) {
		sw_label(ui, "Hello");
		sw_label(ui, "world");
	}
}

int main(void)
{
	sw_app app = {
		.name = "layout-block",
		.width = 200,
		.height = 60,
		.draw = draw,
	};

	return sw_run(&app);
}
