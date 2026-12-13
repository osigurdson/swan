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

static void light(struct swan_ui *ui, uint32_t color)
{
	swan_fill(ui, swan_space(ui, 32, 32), 0, color);
}

/* Draw the state. No clock reads here. */
static void draw(struct swan_ui *ui, void *data)
{
	struct blink *blink = data;

	swan_row(ui, SWAN_ITEMS_CENTER) {
		swan_label(ui, blink->on ? "Blinking" : "Stopped");
		for (int i = 0; i < LIGHTS; i++) {
			light(ui, blink->on && blink->lit == i ? 0xffffcc00 :
								 0xff333338);
		}
		if (swan_button(ui, blink->on ? "Stop" : "Start")) {
			blink->on = !blink->on;
		}
	}

	swan_row(ui, SWAN_ITEMS_CENTER) {
		light(ui, 0xffffcc00);
	}
}

int main(void)
{
	struct blink blink = { .on = true };
	struct swan_app app = {
		.name = "blink",
		.width = 400,
		.height = 80,
		.state = &blink,
		.draw = draw,
		.poll = poll,
		.poll_ms = 100,
	};

	return swan_run(&app);
}
