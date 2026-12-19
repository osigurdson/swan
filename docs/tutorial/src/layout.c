/* A panel with left, centre and right sections, the centre truly centred. */
#include "swan.h"

static void draw(struct swan_ui *ui, void *state)
{
	(void)state;

	swan_row(ui, SWAN_ITEMS_CENTER, SWAN_P(1), SWAN_BG(SWAN_BASE_200),
		 SWAN_ROUNDED_LG) {
		/* The two FLEX_1 sides are always the same width... */
		swan_row(ui, SWAN_FLEX_1, SWAN_GAP(1), SWAN_ITEMS_CENTER) {
			swan_button(ui, "1", SWAN_SM, SWAN_BG(SWAN_PRIMARY));
			swan_button(ui, "2", SWAN_SM, SWAN_GHOST);
			swan_button(ui, "3", SWAN_SM, SWAN_GHOST);
		}
		/* ...so this sits in the middle of the bar. */
		swan_label(ui, "14:05", SWAN_FONT_BOLD);
		swan_row(ui, SWAN_FLEX_1, SWAN_JUSTIFY_END, SWAN_ITEMS_CENTER) {
			swan_label(ui, "vol 40%", SWAN_TEXT(SWAN_MUTED));
			swan_battery(ui, 76, false);
		}
	}
}

int main(void)
{
	struct swan_app app = {
		.name = "layout",
		.width = 440,
		.height = 52,
		.draw = draw,
	};

	return swan_run(&app);
}
