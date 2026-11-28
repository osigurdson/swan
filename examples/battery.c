/* The shipped battery component next to a custom one built in this file.
 *
 * swan_battery comes with swan. clock_pill below is an app's own component:
 * it claims a space with swan_space and draws in it with swan_fill and swan_text,
 * the same building blocks swan_battery uses. */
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
static void clock_pill(struct swan_ui *ui, const char *text, int percent,
		       bool charging)
{
	struct swan_rect space = swan_space(ui, 64, SWAN_ROW_HEIGHT);
	struct swan_rect pill = { space.x, space.y + 2, space.w, space.h - 4 };
	int radius = pill.h / 2;
	uint32_t level = 0xb240444d;

	if (charging) {
		level = 0xb23b4941;
	} else if (percent >= 0 && percent < 15) {
		level = 0xb2be3a44;
	} else if (percent >= 0 && percent < 30) {
		level = 0xb2c8b42d;
	}

	swan_fill(ui, pill, radius, 0xb22c2c32);
	if (percent > 0) {
		int height = pill.h * percent / 100;
		swan_clip_begin(ui, pill, radius);
		swan_fill(ui,
			  (struct swan_rect){ pill.x, pill.y + pill.h - height,
					      pill.w, height },
			  0, level);
		swan_clip_end(ui);
	}
	swan_text(ui, pill.x + (pill.w - swan_text_width(ui, text)) / 2,
		  pill.y + (pill.h - swan_text_height(ui)) / 2, text,
		  0xfffafafa);
}

static void draw(struct swan_ui *ui, void *data)
{
	struct battery *b = data;
	char percent[16];

	if (b->percent < 0) {
		snprintf(percent, sizeof percent, "no battery");
	} else {
		snprintf(percent, sizeof percent, "%d%%", b->percent);
	}

	swan_row(ui, SWAN_ITEMS_CENTER) {
		swan_label(ui, "This laptop");
		swan_battery(ui, b->percent, b->charging);
		swan_label(ui, percent);
	}

	swan_row(ui, SWAN_ITEMS_CENTER) {
		swan_label(ui, "Levels     ");
		swan_battery(ui, 100, false);
		swan_battery(ui, 67, false);
		swan_battery(ui, 25, false);
		swan_battery(ui, 10, false);
		swan_battery(ui, 40, true);
	}

	swan_row(ui, SWAN_ITEMS_CENTER) {
		swan_label(ui, "Custom     ");
		clock_pill(ui, b->clock, b->percent, b->charging);
		clock_pill(ui, "12:34", 67, false);
		clock_pill(ui, "12:34", 20, false);
		clock_pill(ui, "12:34", 10, false);
	}
}

int main(void)
{
	struct battery battery = { .percent = -1 };
	struct swan_app app = {
		.name = "battery",
		.width = 420,
		.height = 128,
		.state = &battery,
		.draw = draw,
		.poll = poll,
		.poll_ms = 1000,
	};

	return swan_run(&app);
}
