/* The finished panel: load on the left, the clock in the middle, battery on
 * the right. Everything in it comes from the earlier chapters. */
#define _POSIX_C_SOURCE 200809L
#include "swan.h"
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define HISTORY 30

struct panel {
	char clock[8];
	char load_text[16];
	float load[HISTORY]; /* percent of all cores, oldest first */
	int cores;
	int battery; /* percent, or -1 if there is none */
	bool charging;
};

static bool read_line(const char *path, char *line, int size)
{
	FILE *f = fopen(path, "r");
	bool ok = f && fgets(line, size, f);

	if (f) {
		fclose(f);
	}
	return ok;
}

static bool poll(void *data)
{
	struct panel *p = data;
	char line[128];
	float load = 0;
	time_t now = time(NULL);

	strftime(p->clock, sizeof p->clock, "%H:%M", localtime(&now));

	if (read_line("/proc/loadavg", line, sizeof line)) {
		sscanf(line, "%f", &load);
	}
	snprintf(p->load_text, sizeof p->load_text, "%.2f", load);
	memmove(p->load, p->load + 1, sizeof p->load - sizeof p->load[0]);
	p->load[HISTORY - 1] = 100.0f * load / p->cores;

	p->battery = -1;
	if (read_line("/sys/class/power_supply/BAT0/capacity", line,
		      sizeof line)) {
		sscanf(line, "%d", &p->battery);
	}
	p->charging = read_line("/sys/class/power_supply/BAT0/status", line,
				sizeof line) &&
		      strncmp(line, "Charging", 8) == 0;
	return true; /* the graph scrolls on every sample */
}

static void draw(struct swan_ui *ui, void *data)
{
	struct panel *p = data;
	char percent[16] = "AC";

	if (p->battery >= 0) {
		snprintf(percent, sizeof percent, "%d%%", p->battery);
	}

	swan_row(ui, SWAN_ITEMS_CENTER, SWAN_PX(2), SWAN_BG(SWAN_BASE_200),
		 SWAN_ROUNDED_LG, SWAN_H_FULL) {
		swan_row(ui, SWAN_FLEX_1, SWAN_ITEMS_CENTER) {
			swan_graph(ui, p->load, HISTORY, SWAN_W(22.5),
				   SWAN_H(5));
			swan_label(ui, p->load_text, SWAN_TEXT(SWAN_MUTED),
				   SWAN_TEXT_XS);
		}
		swan_label(ui, p->clock, SWAN_FONT_BOLD);
		swan_row(ui, SWAN_FLEX_1, SWAN_JUSTIFY_END, SWAN_ITEMS_CENTER) {
			if (p->battery >= 0) {
				swan_battery(ui, p->battery, p->charging);
			}
			swan_label(ui, percent);
		}
	}
}

int main(void)
{
	struct panel panel = { .battery = -1 };

	long cores = sysconf(_SC_NPROCESSORS_ONLN);
	panel.cores = cores > 0 ? (int)cores : 1;
	struct swan_app app = {
		.name = "panel",
		.width = 460,
		.height = 48,
		.state = &panel,
		.draw = draw,
		.poll = poll,
		.poll_ms = 1000,
	};

	return swan_run(&app);
}
