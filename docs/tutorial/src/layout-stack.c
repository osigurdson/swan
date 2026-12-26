/* Rows put children side by side, columns stack them. Gaps set the space. */
#include "swan.h"

static void draw(sw_ui *ui, void *state)
{
	(void)state;

	sw_div(ui) {
		sw_label(ui, "Default gap: 8 px", sw_s.text.muted);
		sw_div(ui, sw_s.flex_row) {
			sw_btn(ui, "One");
			sw_btn(ui, "Two");
			sw_btn(ui, "Three");
		}
		sw_label(ui, "sw_s.gap(0)", sw_s.text.muted);
		sw_div(ui, sw_s.flex_row, sw_s.gap(0)) {
			sw_btn(ui, "One");
			sw_btn(ui, "Two");
			sw_btn(ui, "Three");
		}
		sw_label(ui, "sw_s.gap(4): 16 px", sw_s.text.muted);
		sw_div(ui, sw_s.flex_row, sw_s.gap(4)) {
			sw_btn(ui, "One");
			sw_btn(ui, "Two");
			sw_btn(ui, "Three");
		}
	}
}

int main(void)
{
	sw_app app = {
		.name = "layout-stack",
		.width = 320,
		.height = 240,
		.draw = draw,
	};

	return sw_run(&app);
}
