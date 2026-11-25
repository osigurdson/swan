/* The shipped battery component next to a custom one built in this file.
 *
 * ui_battery comes with swan. clock_pill below is an app's own component:
 * it claims a space with ui_space and draws in it with ui_fill and ui_text,
 * the same building blocks ui_battery uses. */
#include "swan.h"
#include <stdio.h>
#include <string.h>
#include <time.h>

struct battery {
	int percent; /* -1 if there's no battery */
	bool charging;
	char clock[8];
};

static int read_number(const char *path)
{
	FILE *f = fopen(path, "r");
	int value = -1;

	if (f) {
		if (fscanf(f, "%d", &value) != 1) {
			value = -1;
		}
		fclose(f);
	}
	return value;
}

static bool read_charging(void)
{
	FILE *f = fopen("/sys/class/power_supply/BAT0/status", "r");
	char status[32] = "";

	if (f) {
		if (!fgets(status, sizeof status, f)) {
			status[0] = '\0';
		}
		fclose(f);
	}
	return strncmp(status, "Charging", 8) == 0 ||
	       strncmp(status, "Full", 4) == 0;
}

/* Read the battery and the clock; report a change only when something shown
 * on screen changed. */
static bool poll(void *data)
{
	struct battery *b = data;
	struct battery next = { 0 };
	time_t now = time(NULL);

	next.percent = read_number("/sys/class/power_supply/BAT0/capacity");
	next.charging = read_charging();
	strftime(next.clock, sizeof next.clock, "%H:%M", localtime(&now));

	if (memcmp(&next, b, sizeof next) == 0) {
		return false;
	}
	*b = next;
	return true;
}

/* A custom component: the Waybar clock pill. The battery level fills it from
 * the bottom, clipped to the pill's shape, with the time on top. */
static void clock_pill(struct ui *ui, const char *text, int percent,
		       bool charging)
{
	struct ui_rect space = ui_space(ui, 64, UI_ROW_HEIGHT);
	struct ui_rect pill = { space.x, space.y + 2, space.w, space.h - 4 };
	int radius = pill.h / 2;
	uint32_t level = 0xb240444d;

	if (charging) {
		level = 0xb23b4941;
	} else if (percent >= 0 && percent < 15) {
		level = 0xb2be3a44;
	} else if (percent >= 0 && percent < 30) {
		level = 0xb2c8b42d;
	}

	ui_fill(ui, pill, radius, 0xb22c2c32);
	if (percent > 0) {
		int height = pill.h * percent / 100;
		ui_clip_begin(ui, pill, radius);
		ui_fill(ui,
			(struct ui_rect){ pill.x, pill.y + pill.h - height,
					  pill.w, height },
			0, level);
		ui_clip_end(ui);
	}
	ui_text(ui, pill.x + (pill.w - ui_text_width(ui, text)) / 2,
		pill.y + (pill.h - ui_text_height(ui)) / 2, text, 0xfffafafa);
}

static void frame(struct ui *ui, void *data)
{
	struct battery *b = data;
	char percent[16];

	if (b->percent < 0) {
		snprintf(percent, sizeof percent, "no battery");
	} else {
		snprintf(percent, sizeof percent, "%d%%", b->percent);
	}

	ui_row_begin(ui);
	ui_label(ui, "This laptop");
	ui_battery(ui, b->percent, b->charging);
	ui_label(ui, percent);
	ui_row_end(ui);

	ui_row_begin(ui);
	ui_label(ui, "Levels     ");
	ui_battery(ui, 100, false);
	ui_battery(ui, 67, false);
	ui_battery(ui, 25, false);
	ui_battery(ui, 10, false);
	ui_battery(ui, 40, true);
	ui_row_end(ui);

	ui_row_begin(ui);
	ui_label(ui, "Custom     ");
	clock_pill(ui, b->clock, b->percent, b->charging);
	clock_pill(ui, "12:34", 67, false);
	clock_pill(ui, "12:34", 20, false);
	clock_pill(ui, "12:34", 10, false);
	ui_row_end(ui);
}

int main(void)
{
	struct battery battery = { .percent = -1 };
	struct swan_config config = {
		.name = "battery",
		.width = 420,
		.height = 128,
		.state = &battery,
		.frame = frame,
		.poll = poll,
		.poll_ms = 1000,
	};

	return swan_run(&config);
}
