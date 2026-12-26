/* Colour by role: the base layers, the action and hint colours, and status. */
#include "swan.h"

static void draw(sw_ui *ui, void *state)
{
	(void)state;

	sw_div(ui, sw_s.gap(1)) {
		sw_div(ui, sw_s.flex_row, sw_s.gap(1), sw_s.items.center) {
			sw_btn(ui, "Save", sw_s.primary);
			sw_btn(ui, "Cancel", sw_s.ghost);
			sw_label(ui, "Saved 2 min ago", sw_s.text.muted);
		}
		sw_div(ui, sw_s.bg.base_200, sw_s.p(2), sw_s.rounded.md) {
			sw_label(ui, "Base 200 card");
			sw_label(ui, "Base 300 well", sw_s.bg.base_300,
				 sw_s.p(1), sw_s.rounded.md);
		}
		sw_div(ui, sw_s.flex_row, sw_s.gap(1)) {
			sw_label(ui, "Info", sw_s.bg.info, sw_s.p(1),
				 sw_s.rounded.md);
			sw_label(ui, "Success", sw_s.bg.success, sw_s.p(1),
				 sw_s.rounded.md);
			sw_label(ui, "Warning", sw_s.bg.warning, sw_s.p(1),
				 sw_s.rounded.md);
			sw_label(ui, "Error", sw_s.bg.error, sw_s.p(1),
				 sw_s.rounded.md);
		}
	}
}

int main(void)
{
	sw_app app = {
		.name = "colour-roles",
		.width = 360,
		.height = 180,
		.draw = draw,
	};

	return sw_run(&app);
}
