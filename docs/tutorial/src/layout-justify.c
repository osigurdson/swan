/* JUSTIFY places children along a row; a spacer takes all the spare room. */
#include "swan.h"

static void draw(sw_ui *ui, void *state)
{
	(void)state;

	sw_div(ui) {
		sw_label(ui, "sw_s.justify.start (default)", sw_s.text.muted);
		sw_div(ui, sw_s.flex_row, sw_s.w_full, sw_s.justify.start,
		       sw_s.items.center, sw_s.bg.base_200, sw_s.p(1),
		       sw_s.rounded.md) {
			sw_btn(ui, "One", sw_s.sm);
			sw_btn(ui, "Two", sw_s.sm);
		}
		sw_label(ui, "sw_s.justify.center", sw_s.text.muted);
		sw_div(ui, sw_s.flex_row, sw_s.w_full, sw_s.justify.center,
		       sw_s.items.center, sw_s.bg.base_200, sw_s.p(1),
		       sw_s.rounded.md) {
			sw_btn(ui, "One", sw_s.sm);
			sw_btn(ui, "Two", sw_s.sm);
		}
		sw_label(ui, "sw_s.justify.end", sw_s.text.muted);
		sw_div(ui, sw_s.flex_row, sw_s.w_full, sw_s.justify.end,
		       sw_s.items.center, sw_s.bg.base_200, sw_s.p(1),
		       sw_s.rounded.md) {
			sw_btn(ui, "One", sw_s.sm);
			sw_btn(ui, "Two", sw_s.sm);
		}
		sw_label(ui, "A spacer between two labels", sw_s.text.muted);
		sw_div(ui, sw_s.flex_row, sw_s.w_full, sw_s.items.center,
		       sw_s.bg.base_200, sw_s.p(1), sw_s.rounded.md) {
			sw_label(ui, "Left");
			sw_spacer(ui);
			sw_label(ui, "Right");
		}
	}
}

int main(void)
{
	sw_app app = {
		.name = "layout-justify",
		.width = 360,
		.height = 300,
		.draw = draw,
	};

	return sw_run(&app);
}
