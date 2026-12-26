/* One layout for a phone-sized window and a wide one. */
#include "swan.h"

static void draw(sw_ui *ui, void *state)
{
	(void)state;

	const sw_style card = SW_STYLE(sw_s.p(3), sw_s.flex_1, sw_s.bg.base_200,
				       sw_s.rounded.lg);

	if (sw_tiny(ui)) {
		sw_label(ui, "21\u00b0", sw_s.text.xl, sw_s.font.bold);
		return;
	}
	sw_div(ui, sw_sm(ui) ? sw_s.flex_row : sw_s.flex_col) {
		sw_div(ui, card) {
			sw_label(ui, "Now", sw_s.text.muted);
			sw_label(ui, "21\u00b0 Sunny", sw_s.text.lg);
		}
		sw_div(ui, card) {
			sw_label(ui, "Tonight", sw_s.text.muted);
			sw_label(ui, "12\u00b0 Clear", sw_s.text.lg);
		}
	}
}

int main(void)
{
	sw_app app = {
		.name = "layout-responsive",
		.width = 320,
		.height = 190,
		.draw = draw,
	};

	return sw_run(&app);
}
