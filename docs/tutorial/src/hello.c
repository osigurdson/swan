/* The smallest swan app: a window with one line of text. */
#include "swan.h"

static void draw(struct swan_ui *ui, void *state)
{
	(void)state;
	swan_label(ui, "Hello, swan");
}

int main(void)
{
	struct swan_app app = {
		.name = "hello",
		.width = 240,
		.height = 40,
		.draw = draw,
	};

	return swan_run(&app);
}
