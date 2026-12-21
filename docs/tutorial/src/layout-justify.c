/* JUSTIFY places children along a row; a spacer takes all the spare room. */
#include "swan.h"

static void draw(struct swan_ui *ui, void *state)
{
	(void)state;

	swan_col(ui) {
		swan_label(ui, "SWAN_JUSTIFY_START (default)", SWAN_TEXT(SWAN_MUTED));
		swan_row(ui, SWAN_W_FULL, SWAN_JUSTIFY_START, SWAN_ITEMS_CENTER,
			 SWAN_BG(SWAN_BASE_200), SWAN_P(1), SWAN_ROUNDED_MD) {
			swan_button(ui, "One", SWAN_SM);
			swan_button(ui, "Two", SWAN_SM);
		}
		swan_label(ui, "SWAN_JUSTIFY_CENTER", SWAN_TEXT(SWAN_MUTED));
		swan_row(ui, SWAN_W_FULL, SWAN_JUSTIFY_CENTER, SWAN_ITEMS_CENTER,
			 SWAN_BG(SWAN_BASE_200), SWAN_P(1), SWAN_ROUNDED_MD) {
			swan_button(ui, "One", SWAN_SM);
			swan_button(ui, "Two", SWAN_SM);
		}
		swan_label(ui, "SWAN_JUSTIFY_END", SWAN_TEXT(SWAN_MUTED));
		swan_row(ui, SWAN_W_FULL, SWAN_JUSTIFY_END, SWAN_ITEMS_CENTER,
			 SWAN_BG(SWAN_BASE_200), SWAN_P(1), SWAN_ROUNDED_MD) {
			swan_button(ui, "One", SWAN_SM);
			swan_button(ui, "Two", SWAN_SM);
		}
		swan_label(ui, "A spacer between two labels", SWAN_TEXT(SWAN_MUTED));
		swan_row(ui, SWAN_W_FULL, SWAN_ITEMS_CENTER, SWAN_BG(SWAN_BASE_200),
			 SWAN_P(1), SWAN_ROUNDED_MD) {
			swan_label(ui, "Left");
			swan_spacer(ui);
			swan_label(ui, "Right");
		}
	}
}

int main(void)
{
	struct swan_app app = {
		.name = "layout-justify",
		.width = 360,
		.height = 300,
		.draw = draw,
	};

	return swan_run(&app);
}
