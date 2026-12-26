/* Button sizes and variants, and a button that is disabled at zero. */
#include "swan.h"
#include <stdio.h>

struct counter {
	int count;
};

static void draw(sw_ui *ui, void *data)
{
	struct counter *c = data;
	char text[16];

	snprintf(text, sizeof text, "Count %d", c->count);
	sw_div(ui, sw_s.flex_row, sw_s.items.center) {
		sw_btn(ui, "Small", sw_s.sm, sw_s.primary);
		sw_btn(ui, "Default", sw_s.secondary);
		sw_btn(ui, "Large", sw_s.lg, sw_s.accent);
		sw_btn(ui, "Outline", sw_s.outline);
		sw_btn(ui, "Ghost", sw_s.ghost);
	}
	sw_div(ui, sw_s.flex_row, sw_s.items.center) {
		sw_label(ui, text);
		if (sw_btn(ui, "Up"))
			c->count++;
		if (sw_btn(ui, "Down", sw_s.disabled(c->count == 0)))
			c->count--;
	}
}

int main(void)
{
	struct counter counter = { 0 };
	sw_app app = {
		.name = "widgets-buttons",
		.width = 440,
		.height = 100,
		.state = &counter,
		.draw = draw,
	};

	return sw_run(&app);
}
