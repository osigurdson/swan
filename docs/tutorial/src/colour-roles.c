/* Colour by role: the base layers, the action and hint colours, and status. */
#include "swan.h"

static void draw(struct swan_ui *ui, void *state)
{
	(void)state;

	swan_col(ui, SWAN_GAP(1)) {
		swan_row(ui, SWAN_GAP(1), SWAN_ITEMS_CENTER) {
			swan_button(ui, "Save", SWAN_BG(SWAN_PRIMARY));
			swan_button(ui, "Cancel", SWAN_GHOST);
			swan_label(ui, "Saved 2 min ago", SWAN_TEXT(SWAN_MUTED));
		}
		swan_col(ui, SWAN_BG(SWAN_BASE_200), SWAN_P(2), SWAN_ROUNDED_MD) {
			swan_label(ui, "Base 200 card");
			swan_label(ui, "Base 300 well", SWAN_BG(SWAN_BASE_300),
				   SWAN_P(1), SWAN_ROUNDED_MD);
		}
		swan_row(ui, SWAN_GAP(1)) {
			swan_label(ui, "Info", SWAN_BG(SWAN_INFO), SWAN_P(1),
				   SWAN_ROUNDED_MD);
			swan_label(ui, "Success", SWAN_BG(SWAN_SUCCESS), SWAN_P(1),
				   SWAN_ROUNDED_MD);
			swan_label(ui, "Warning", SWAN_BG(SWAN_WARNING), SWAN_P(1),
				   SWAN_ROUNDED_MD);
			swan_label(ui, "Error", SWAN_BG(SWAN_ERROR), SWAN_P(1),
				   SWAN_ROUNDED_MD);
		}
	}
}

int main(void)
{
	struct swan_app app = {
		.name = "colour-roles",
		.width = 360,
		.height = 180,
		.draw = draw,
	};

	return swan_run(&app);
}
