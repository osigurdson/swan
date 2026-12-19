/* Live memory use, with a minute of history. */
#include "swan.h"
#include <stdio.h>
#include <string.h>

#define HISTORY 60

struct meter {
	float used; /* percent */
	char text[48];
	float history[HISTORY]; /* oldest first */
	bool paused;
};

/* MemTotal and MemAvailable, in kB. */
static bool read_memory(unsigned long *total, unsigned long *available)
{
	FILE *f = fopen("/proc/meminfo", "r");
	char line[128];

	*total = *available = 0;
	if (!f) {
		return false;
	}
	while (fgets(line, sizeof line, f)) {
		sscanf(line, "MemTotal: %lu kB", total);
		sscanf(line, "MemAvailable: %lu kB", available);
	}
	fclose(f);
	return *total > 0;
}

static bool poll(void *data)
{
	struct meter *m = data;
	unsigned long total, available;

	if (m->paused || !read_memory(&total, &available)) {
		return false;
	}
	double used = total - available;
	m->used = (float)(100.0 * used / total);
	snprintf(m->text, sizeof m->text, "%.1f / %.1f GiB", used / 1048576,
		 total / 1048576.0);

	/* Scroll left by one and add the new sample on the right. */
	memmove(m->history, m->history + 1,
		sizeof m->history - sizeof m->history[0]);
	m->history[HISTORY - 1] = m->used;
	return true;
}

static void draw(struct swan_ui *ui, void *data)
{
	struct meter *m = data;

	swan_row(ui, SWAN_ITEMS_CENTER) {
		swan_label(ui, "Memory", SWAN_FONT_BOLD);
		swan_label(ui, m->text, SWAN_TEXT(SWAN_MUTED));
		swan_spacer(ui);
		if (swan_button(ui, m->paused ? "Resume" : "Pause", SWAN_SM,
				SWAN_GHOST)) {
			m->paused = !m->paused;
		}
	}
	swan_progress(ui, m->used, SWAN_W_FULL,
		      SWAN_BG(m->used > 85 ? SWAN_ERROR : SWAN_PRIMARY));
	swan_graph(ui, m->history, HISTORY, SWAN_W_FULL, SWAN_GROW(1));
}

int main(void)
{
	struct meter meter = { 0 };
	struct swan_app app = {
		.name = "meter",
		.width = 360,
		.height = 160,
		.state = &meter,
		.draw = draw,
		.poll = poll,
		.poll_ms = 1000,
	};

	return swan_run(&app);
}
