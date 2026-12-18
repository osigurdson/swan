/* A tally counter: buttons change the state inside draw. */
#include "swan.h"
#include <stdio.h>

#define GOAL 8

struct counter {
	int count; /* glasses of water so far */
};

static void draw(struct swan_ui *ui, void *data)
{
	struct counter *c = data;
	char text[32];

	snprintf(text, sizeof text, "%d of %d glasses", c->count, GOAL);
	swan_label(ui, text, SWAN_TEXT_LG, SWAN_BOLD);
	swan_progress(ui, 100.0f * c->count / GOAL, SWAN_W_FULL,
		      SWAN_BG(c->count >= GOAL ? SWAN_SUCCESS : SWAN_PRIMARY));

	swan_row(ui, SWAN_ITEMS_CENTER) {
		if (swan_button(ui, "Drink", SWAN_BG(SWAN_PRIMARY))) {
			c->count++;
		}
		if (swan_button(ui, "Undo", SWAN_OUTLINE) && c->count > 0) {
			c->count--;
		}
		swan_spacer(ui);
		if (swan_button(ui, "Reset", SWAN_GHOST, SWAN_SM)) {
			c->count = 0;
		}
	}
}

int main(void)
{
	struct counter counter = { .count = 3 };
	struct swan_app app = {
		.name = "counter",
		.width = 320,
		.height = 104,
		.state = &counter,
		.draw = draw,
	};

	return swan_run(&app);
}
