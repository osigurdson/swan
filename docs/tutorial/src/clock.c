/* A clock: poll reads the time, draw shows it. */
#include "swan.h"
#include <string.h>
#include <time.h>

struct clock_state {
	char time[16];
	char date[32];
};

static bool poll(void *data)
{
	struct clock_state *c = data;
	struct clock_state next = { 0 };
	time_t now = time(NULL);
	struct tm *tm = localtime(&now);

	strftime(next.time, sizeof next.time, "%H:%M:%S", tm);
	strftime(next.date, sizeof next.date, "%A %e %B", tm);
	if (memcmp(&next, c, sizeof next) == 0) {
		return false; /* nothing new: don't redraw */
	}
	*c = next;
	return true;
}

static void draw(struct swan_ui *ui, void *data)
{
	struct clock_state *c = data;

	swan_col(ui, SWAN_H_FULL, SWAN_CENTER, SWAN_GAP(0.5)) {
		swan_label(ui, c->time, SWAN_TEXT_2XL, SWAN_FONT_BOLD);
		swan_label(ui, c->date, SWAN_TEXT(SWAN_MUTED));
	}
}

int main(void)
{
	struct clock_state state = { 0 };
	struct swan_app app = {
		.name = "clock",
		.width = 240,
		.height = 80,
		.state = &state,
		.draw = draw,
		.poll = poll,
		.poll_ms = 250,
	};

	return swan_run(&app);
}
