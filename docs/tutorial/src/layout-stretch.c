/* Items stretch across a row by default. SWAN_ITEMS_CENTER lines them up. */
#include "swan.h"

static void draw(struct swan_ui *ui, void *state)
{
	(void)state;

	swan_col(ui) {
		swan_label(ui, "Default: children stretch", SWAN_TEXT(SWAN_MUTED));
		swan_row(ui, SWAN_H(12), SWAN_BG(SWAN_BASE_200), SWAN_P(1), SWAN_ROUNDED_MD) {
			swan_label(ui, "Balance");
			swan_button(ui, "Top up", SWAN_SM, SWAN_BG(SWAN_PRIMARY));
		}
		swan_label(ui, "SWAN_ITEMS_CENTER", SWAN_TEXT(SWAN_MUTED));
		swan_row(ui, SWAN_H(12), SWAN_ITEMS_CENTER, SWAN_BG(SWAN_BASE_200),
			 SWAN_P(1), SWAN_ROUNDED_MD) {
			swan_label(ui, "Balance");
			swan_button(ui, "Top up", SWAN_SM, SWAN_BG(SWAN_PRIMARY));
		}
	}
}

int main(void)
{
	struct swan_app app = {
		.name = "layout-stretch",
		.width = 320,
		.height = 180,
		.draw = draw,
	};

	return swan_run(&app);
}
