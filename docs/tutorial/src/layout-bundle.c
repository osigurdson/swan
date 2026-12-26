/* Two cards that share a bundle of styles. */
#include "swan.h"

static void draw(sw_ui *ui, void *state)
{
	(void)state;

	const sw_style card = SW_STYLE(sw_s.p(3), sw_s.gap(1), sw_s.flex_1,
				       sw_s.bg.base_200, sw_s.rounded.lg);

	sw_div(ui, sw_s.flex_row) {
		sw_div(ui, card) {
			sw_label(ui, "Inbox", sw_s.font.bold);
			sw_label(ui, "3 unread", sw_s.text.muted);
		}
		sw_div(ui, card, sw_s.bg.primary) {
			sw_label(ui, "Today", sw_s.font.bold);
			sw_label(ui, "2 meetings");
		}
	}
}

int main(void)
{
	sw_app app = {
		.name = "layout-bundle",
		.width = 320,
		.height = 88,
		.draw = draw,
	};

	return sw_run(&app);
}
