/* Three lights that blink in turn, and a button that stops and starts them. */
#include "swan.h"
#include <time.h>

#define LIGHTS 3

struct blink {
	int lit; /* which light the clock says is lit */
	bool on;
};

/* Read the clock. Only report a change when the lit light moves on. */
static bool poll(void *data)
{
	struct blink *blink = data;
	int lit = (int)(time(NULL) % LIGHTS);

	if (lit == blink->lit) {
		return false;
	}
	blink->lit = lit;
	return true;
}

/* Draw the state. No clock reads here. */
static void frame(struct ui *ui, void *data)
{
	struct blink *blink = data;

	ui_row_begin(ui);
	ui_label(ui, blink->on ? "Blinking" : "Stopped");
	for (int i = 0; i < LIGHTS; i++) {
		ui_box(ui,
		       blink->on && blink->lit == i ? 0xffffcc00 : 0xff333338);
	}
	if (ui_button(ui, blink->on ? "Stop" : "Start")) {
		blink->on = !blink->on;
	}
	ui_row_end(ui);

	ui_row_begin(ui);
	ui_box(ui, 0xffffcc00);
	ui_row_end(ui);
}

int main(void)
{
	struct blink blink = { .on = true };
	struct swan_config config = {
		.name = "blink",
		.width = 400,
		.height = 80,
		.state = &blink,
		.frame = frame,
		.poll = poll,
		.poll_ms = 100,
	};

	return swan_run(&config);
}
