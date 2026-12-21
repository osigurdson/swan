/* Button sizes and variants, and a button that is disabled at zero. */
#include "swan.h"
#include <stdio.h>

struct counter {
	int count;
};

static void draw(struct swan_ui *ui, void *data)
{
	struct counter *c = data;
	char text[16];

	snprintf(text, sizeof text, "Count %d", c->count);
	swan_row(ui, SWAN_ITEMS_CENTER) {
		swan_button(ui, "Small", SWAN_SM, SWAN_BG(SWAN_PRIMARY));
		swan_button(ui, "Default", SWAN_BG(SWAN_SECONDARY));
		swan_button(ui, "Large", SWAN_LG, SWAN_BG(SWAN_ACCENT));
		swan_button(ui, "Outline", SWAN_OUTLINE);
		swan_button(ui, "Ghost", SWAN_GHOST);
	}
	swan_row(ui, SWAN_ITEMS_CENTER) {
		swan_label(ui, text);
		if (swan_button(ui, "Up"))
			c->count++;
		if (swan_button(ui, "Down", SWAN_DISABLED(c->count == 0)))
			c->count--;
	}
}

int main(void)
{
	struct counter counter = { 0 };
	struct swan_app app = {
		.name = "widgets-buttons",
		.width = 440,
		.height = 100,
		.state = &counter,
		.draw = draw,
	};

	return swan_run(&app);
}
