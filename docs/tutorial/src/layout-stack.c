/* Rows put children side by side, columns stack them. Gaps set the space. */
#include "swan.h"

static void draw(struct swan_ui *ui, void *state)
{
	(void)state;

	swan_col(ui) {
		swan_label(ui, "Default gap: 8 px", SWAN_TEXT(SWAN_MUTED));
		swan_row(ui) {
			swan_button(ui, "One");
			swan_button(ui, "Two");
			swan_button(ui, "Three");
		}
		swan_label(ui, "SWAN_GAP(0)", SWAN_TEXT(SWAN_MUTED));
		swan_row(ui, SWAN_GAP(0)) {
			swan_button(ui, "One");
			swan_button(ui, "Two");
			swan_button(ui, "Three");
		}
		swan_label(ui, "SWAN_GAP(4): 16 px", SWAN_TEXT(SWAN_MUTED));
		swan_row(ui, SWAN_GAP(4)) {
			swan_button(ui, "One");
			swan_button(ui, "Two");
			swan_button(ui, "Three");
		}
	}
}

int main(void)
{
	struct swan_app app = {
		.name = "layout-stack",
		.width = 320,
		.height = 240,
		.draw = draw,
	};

	return swan_run(&app);
}
