/* One reader: poll reads RAM, and draw shows the percentage and a bar. */
#include "swan.h"
#include "swan-system.h"
#include <stdio.h>

struct ram {
	struct swansys_memory memory;
	bool ready;
};

static bool poll(void *data)
{
	struct ram *r = data;
	struct swansys_memory next;

	if (!swansys_read_memory(&next))
		return false;
	/* Only the whole percentage is shown, so only that can cause a redraw. */
	if (r->ready && (int)next.percent == (int)r->memory.percent)
		return false;
	r->memory = next;
	r->ready = true;
	return true;
}

static void draw(struct swan_ui *ui, void *data)
{
	struct ram *r = data;
	char text[32] = "RAM --";

	if (r->ready)
		snprintf(text, sizeof text, "RAM %.0f%%", r->memory.percent);
	swan_col(ui, SWAN_W_FULL, SWAN_H_FULL, SWAN_CENTER, SWAN_GAP(2)) {
		swan_label(ui, text, SWAN_TEXT_LG, SWAN_FONT_BOLD);
		swan_progress(ui, r->memory.percent, SWAN_W_PX(200));
	}
}

int main(void)
{
	struct ram ram = { 0 };
	struct swan_app app = {
		.name = "memory",
		.width = 240,
		.height = 120,
		.state = &ram,
		.draw = draw,
		.poll = poll,
		.poll_ms = 1000,
	};

	return swan_run(&app);
}
