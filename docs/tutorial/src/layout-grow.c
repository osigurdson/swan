/* GROW shares the room a row has left after its fixed children. FLEX_1 starts
 * every sibling from zero, so the siblings come out the same width. */
#include "swan.h"

static void draw(struct swan_ui *ui, void *state)
{
	(void)state;

	swan_col(ui) {
		swan_label(ui, "A fixed 80 px, then GROW(1) and GROW(2)",
			   SWAN_TEXT(SWAN_MUTED));
		swan_row(ui, SWAN_W_FULL, SWAN_GAP(1)) {
			swan_row(ui, SWAN_W_PX(80), SWAN_BG(SWAN_BASE_300), SWAN_P(1),
				 SWAN_ROUNDED_MD) {
				swan_label(ui, "80 px");
			}
			swan_row(ui, SWAN_GROW(1), SWAN_BG(SWAN_PRIMARY), SWAN_P(1),
				 SWAN_ROUNDED_MD) {
				swan_label(ui, "GROW(1)");
			}
			swan_row(ui, SWAN_GROW(2), SWAN_BG(SWAN_SECONDARY), SWAN_P(1),
				 SWAN_ROUNDED_MD) {
				swan_label(ui, "GROW(2)");
			}
		}

		swan_label(ui, "Two FLEX_1 siblings, different labels",
			   SWAN_TEXT(SWAN_MUTED));
		swan_row(ui, SWAN_W_FULL, SWAN_GAP(1)) {
			swan_row(ui, SWAN_FLEX_1, SWAN_BG(SWAN_BASE_300), SWAN_P(1),
				 SWAN_ROUNDED_MD) {
				swan_label(ui, "short");
			}
			swan_row(ui, SWAN_FLEX_1, SWAN_BG(SWAN_BASE_300), SWAN_P(1),
				 SWAN_ROUNDED_MD) {
				swan_label(ui, "a longer label");
			}
		}
	}
}

int main(void)
{
	struct swan_app app = {
		.name = "layout-grow",
		.width = 360,
		.height = 160,
		.draw = draw,
	};

	return swan_run(&app);
}
