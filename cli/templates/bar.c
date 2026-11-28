/* A starter bar: a clock and a button.
 *
 * Run it with `swan run bar --watch`, then edit and save to see your changes.
 * swan.h lists everything you can call; `swan path` prints where it is. */
#include "swan.h"
#include <stdio.h>
#include <string.h>
#include <time.h>

struct bar {
	char time[16];
	int clicks;
};

/* Read the system into the state. Return true when something changed, so the
 * bar is drawn again. */
static bool poll(void *data)
{
	struct bar *bar = data;
	char now[sizeof bar->time];
	time_t t = time(NULL);

	strftime(now, sizeof now, "%H:%M:%S", localtime(&t));
	if (strcmp(now, bar->time) == 0) {
		return false;
	}
	memcpy(bar->time, now, sizeof now);
	return true;
}

/* Draw the state. Widgets return true when they were used, so the state can
 * change here too. */
static void draw(struct swan_ui *ui, void *data)
{
	struct bar *bar = data;
	char label[32];

	snprintf(label, sizeof label, "Clicked %d", bar->clicks);

	swan_row(ui, SWAN_ITEMS_CENTER) {
		swan_label(ui, bar->time);
		if (swan_button(ui, label)) {
			bar->clicks++;
		}
	}
}

int main(void)
{
	struct bar bar = { 0 };
	struct swan_app app = {
		.name = "bar",
		.width = 320,
		.height = 48,
		.state = &bar,
		.draw = draw,
		.poll = poll,
		.poll_ms = 250,
	};

	return swan_run(&app);
}
