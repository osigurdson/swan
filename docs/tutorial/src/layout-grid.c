/* Six equal boxes, three to a line. */
#include "swan.h"

static void draw(sw_ui *ui, void *state)
{
	(void)state;

	const char *days[] = { "Mon", "Tue", "Wed", "Thu", "Fri", "Sat" };

	sw_div(ui, sw_s.grid_cols(3)) {
		for (int i = 0; i < 6; i++) {
			sw_label(ui, days[i], sw_s.p(2), sw_s.bg.base_200,
				 sw_s.rounded.md, sw_s.text.center);
		}
	}
}

int main(void)
{
	sw_app app = {
		.name = "layout-grid",
		.width = 320,
		.height = 108,
		.draw = draw,
	};

	return sw_run(&app);
}
