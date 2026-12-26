/* Padding goes inside a container's background; sizes fix a container's box. */
#include "swan.h"

static void draw(sw_ui *ui, void *state)
{
	(void)state;

	sw_div(ui) {
		sw_label(ui, "sw_s.p(2): 8 px all round", sw_s.text.muted);
		sw_div(ui, sw_s.flex_row, sw_s.bg.base_200, sw_s.p(2),
		       sw_s.rounded.md) {
			sw_label(ui, "padded");
		}
		sw_label(ui, "sw_s.px(6) and sw_s.py(1)", sw_s.text.muted);
		sw_div(ui, sw_s.flex_row, sw_s.bg.base_200, sw_s.px(6),
		       sw_s.py(1), sw_s.rounded.md) {
			sw_label(ui, "padded");
		}
		sw_label(ui, "sw_s.w_px(120) and sw_s.h(10)", sw_s.text.muted);
		sw_div(ui, sw_s.flex_row, sw_s.w_px(120), sw_s.h(10),
		       sw_s.items.center, sw_s.bg.base_200, sw_s.p(1),
		       sw_s.rounded.md) {
			sw_label(ui, "fixed");
		}
	}
}

int main(void)
{
	sw_app app = {
		.name = "layout-spacing",
		.width = 320,
		.height = 240,
		.draw = draw,
	};

	return sw_run(&app);
}
