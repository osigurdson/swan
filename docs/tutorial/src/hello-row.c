#include "swan.h"
#include <stdio.h>

struct counter {
	int clicks;
};

static void draw(sw_ui *ui, void *data)
{
	struct counter *c = data;
	char label[32];

	snprintf(label, sizeof label, "Clicked %d", c->clicks);

	sw_div(ui, sw_s.flex_row, sw_s.w_full, sw_s.h_full, sw_s.items.center,
	       sw_s.justify.center) {
		sw_label(ui, "Hello, Swan!");
		if (sw_btn(ui, label)) {
			c->clicks++;
		}
	}
}

int main(void)
{
	struct counter counter = { 0 };
	sw_app app = {
		.width = 240,
		.height = 160,
		.state = &counter,
		.draw = draw,
	};

	return sw_run(&app);
}
