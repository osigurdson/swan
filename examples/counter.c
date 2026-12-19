/* A fitted window with two buttons and a disabled state. */
#include "swan.h"
#include <stdio.h>

struct state {
	int count;
};

static void draw(struct swan_ui *ui, void *data)
{
	struct state *state = data;
	char text[32];
	snprintf(text, sizeof text, "Value: %d", state->count);
	swan_label(ui, text);
	swan_row(ui, SWAN_ITEMS_CENTER) {
		if (swan_button(ui, "Up")) {
			state->count++;
		}

		if (swan_button(ui, "Down", SWAN_DISABLED(state->count == 0))) {
			state->count--;
		}
	}
}

int main(void)
{
	struct state state = { .count = 0 };
	struct swan_app app = {
		.name = "counter",
		.draw = draw,
		.state = &state,
	};
	return swan_run(&app);
}
