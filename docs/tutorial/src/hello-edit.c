#include "swan.h"
#include <stdio.h>

struct counter {
	int clicks;
};

static void draw(struct swan_ui *ui, void *data)
{
	struct counter *c = data;
	char label[32];

	snprintf(label, sizeof label, "Clicked %d", c->clicks);

	swan_col(ui, SWAN_W_FULL, SWAN_H_FULL, SWAN_CENTER) {
		swan_label(ui, "Hello, watch mode!");
		if (swan_button(ui, label)) {
			c->clicks++;
		}
	}
}

int main(void)
{
	struct counter counter = { 0 };
	struct swan_app app = {
		.width = 240,
		.height = 160,
		.state = &counter,
		.draw = draw,
	};

	return swan_run(&app);
}
