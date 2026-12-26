/* GROW shares the room a row has left after its fixed children. FLEX_1 starts
 * every sibling from zero, so the siblings come out the same width. */
#include "swan.h"

static void draw(sw_ui *ui, void *state)
{
	(void)state;

	sw_div(ui) {
		sw_label(ui, "A fixed 80 px, then GROW(1) and GROW(2)",
			 sw_s.text.muted);
		sw_div(ui, sw_s.flex_row, sw_s.w_full, sw_s.gap(1)) {
			sw_div(ui, sw_s.flex_row, sw_s.w_px(80),
			       sw_s.bg.base_300, sw_s.p(1), sw_s.rounded.md) {
				sw_label(ui, "80 px");
			}
			sw_div(ui, sw_s.flex_row, sw_s.grow(1), sw_s.bg.primary,
			       sw_s.p(1), sw_s.rounded.md) {
				sw_label(ui, "GROW(1)");
			}
			sw_div(ui, sw_s.flex_row, sw_s.grow(2),
			       sw_s.bg.secondary, sw_s.p(1), sw_s.rounded.md) {
				sw_label(ui, "GROW(2)");
			}
		}

		sw_label(ui, "Two FLEX_1 siblings, different labels",
			 sw_s.text.muted);
		sw_div(ui, sw_s.flex_row, sw_s.w_full, sw_s.gap(1)) {
			sw_div(ui, sw_s.flex_row, sw_s.flex_1, sw_s.bg.base_300,
			       sw_s.p(1), sw_s.rounded.md) {
				sw_label(ui, "short");
			}
			sw_div(ui, sw_s.flex_row, sw_s.flex_1, sw_s.bg.base_300,
			       sw_s.p(1), sw_s.rounded.md) {
				sw_label(ui, "a longer label");
			}
		}
	}
}

int main(void)
{
	sw_app app = {
		.name = "layout-grow",
		.width = 360,
		.height = 160,
		.draw = draw,
	};

	return sw_run(&app);
}
