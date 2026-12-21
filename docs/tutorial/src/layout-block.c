/* Two labels side by side, with a gap of 4 px between them. */
#include "swan.h"

static void draw(struct swan_ui *ui, void *state)
{
	(void)state;

	swan_row(ui, SWAN_GAP(1)) {
		swan_label(ui, "Hello");
		swan_label(ui, "world");
	}
}

int main(void)
{
	struct swan_app app = {
		.name = "layout-block",
		.width = 200,
		.height = 60,
		.draw = draw,
	};

	return swan_run(&app);
}
