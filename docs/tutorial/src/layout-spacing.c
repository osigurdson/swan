/* Padding goes inside a container's background; sizes fix a container's box. */
#include "swan.h"

static void draw(struct swan_ui *ui, void *state)
{
	(void)state;

	swan_col(ui) {
		swan_label(ui, "SWAN_P(2): 8 px all round", SWAN_TEXT(SWAN_MUTED));
		swan_row(ui, SWAN_BG(SWAN_BASE_200), SWAN_P(2), SWAN_ROUNDED_MD) {
			swan_label(ui, "padded");
		}
		swan_label(ui, "SWAN_PX(6) and SWAN_PY(1)", SWAN_TEXT(SWAN_MUTED));
		swan_row(ui, SWAN_BG(SWAN_BASE_200), SWAN_PX(6), SWAN_PY(1),
			 SWAN_ROUNDED_MD) {
			swan_label(ui, "padded");
		}
		swan_label(ui, "SWAN_W_PX(120) and SWAN_H(10)", SWAN_TEXT(SWAN_MUTED));
		swan_row(ui, SWAN_W_PX(120), SWAN_H(10), SWAN_ITEMS_CENTER,
			 SWAN_BG(SWAN_BASE_200), SWAN_P(1), SWAN_ROUNDED_MD) {
			swan_label(ui, "fixed");
		}
	}
}

int main(void)
{
	struct swan_app app = {
		.name = "layout-spacing",
		.width = 320,
		.height = 240,
		.draw = draw,
	};

	return swan_run(&app);
}
