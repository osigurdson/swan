/* A bottom bar with a clock, a counter button and a brightness slider. */
#include "swan.h"
#include <stdio.h>
#include <time.h>

struct clock_state {
	int clicks;
	bool night_mode;
	int brightness;
};

static void frame(struct ui *ui, void *data)
{
	struct clock_state *state = data;
	char text[64];
	time_t now = time(NULL);

	strftime(text, sizeof text, "%H:%M:%S", localtime(&now));

	ui_row_begin(ui);
	ui_label(ui, text);
	if (ui_button(ui, "Click")) {
		state->clicks++;
	}
	snprintf(text, sizeof text, "%d clicks", state->clicks);
	ui_label(ui, text);
	ui_row_end(ui);

	ui_row_begin(ui);
	ui_toggle(ui, "Night", &state->night_mode);
	ui_slider(ui, "Brightness", &state->brightness, 0, 100);
	ui_row_end(ui);

	if (ui_button(ui, "Close")) {
		ui_close(ui);
	}
}

int main(void)
{
	struct clock_state state = { .brightness = 50 };
	struct swan_config config = {
		.name = "clock",
		.anchor = SWAN_BOTTOM | SWAN_LEFT | SWAN_RIGHT,
		.height = 40,
		.reserve_space = true,
		.state = &state,
		.frame = frame,
	};

	return swan_run(&config);
}
