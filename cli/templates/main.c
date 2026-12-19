#include "swan.h"

static void draw(struct swan_ui *ui, void *state)
{
	(void)state;
	swan_label(ui, "Hello");
}

int main(void)
{
	struct swan_app app = {
		.name = "app",
		.draw = draw,
	};
	return swan_run(&app);
}
