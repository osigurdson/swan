/* Items stretch across a row by default. sw_s.items.center lines them up. */
#include "swan.h"

static void draw(sw_ui *ui, void *state)
{
	(void)state;

	sw_div(ui) {
		sw_label(ui, "Default: children stretch", sw_s.text.muted);
		sw_div(ui, sw_s.flex_row, sw_s.h(12), sw_s.bg.base_200,
		       sw_s.p(1), sw_s.rounded.md) {
			sw_label(ui, "Balance");
			sw_btn(ui, "Top up", sw_s.sm, sw_s.primary);
		}
		sw_label(ui, "sw_s.items.center", sw_s.text.muted);
		sw_div(ui, sw_s.flex_row, sw_s.h(12), sw_s.items.center,
		       sw_s.bg.base_200, sw_s.p(1), sw_s.rounded.md) {
			sw_label(ui, "Balance");
			sw_btn(ui, "Top up", sw_s.sm, sw_s.primary);
		}
	}
}

int main(void)
{
	sw_app app = {
		.name = "layout-stretch",
		.width = 320,
		.height = 180,
		.draw = draw,
	};

	return sw_run(&app);
}
