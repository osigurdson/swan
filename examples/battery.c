/* The shipped battery component next to a custom one built in this file.
 *
 * swc_battery comes with swan. clock_pill below is an app's own component:
 * it claims a space with sw_space and draws in it. The _argb calls take raw colours,
 * for a pill that looks the same in every theme. */
#include "swan.h"
#include "swan-system.h"
#include <stdio.h>
#include <string.h>
#include <time.h>

struct battery {
	int percent; /* -1 if there's no battery */
	bool charging;
	char clock[8];
};

/* Read the battery and the clock; report a change only when something shown
 * on screen changed. */
static bool poll(void *data)
{
	struct battery *b = data;
	struct battery next = { 0 };
	time_t now = time(NULL);

	struct swansys_battery_info info;
	swansys_read_battery(&info);
	next.percent = info.percent;
	next.charging = info.charging || info.full;
	strftime(next.clock, sizeof next.clock, "%H:%M", localtime(&now));

	if (memcmp(&next, b, sizeof next) == 0) {
		return false;
	}
	*b = next;
	return true;
}

/* A custom component: the Waybar clock pill. The battery level fills it from
 * the bottom, clipped to the pill's shape, with the time on top. */
static void clock_pill(sw_ui *ui, const char *text, int percent, bool charging)
{
	sw_rect space = sw_space(ui, 64, SW_ROW_HEIGHT);
	sw_rect pill = { space.x, space.y + 2, space.w, space.h - 4 };
	int radius = pill.h / 2;
	uint32_t level = 0xb240444d;

	if (charging) {
		level = 0xb23b4941;
	} else if (percent >= 0 && percent < 15) {
		level = 0xb2be3a44;
	} else if (percent >= 0 && percent < 30) {
		level = 0xb2c8b42d;
	}

	sw_fill_argb(ui, pill, radius, 0xb22c2c32);
	if (percent > 0) {
		int height = pill.h * percent / 100;
		sw_rect fill = { pill.x, pill.y + pill.h - height, pill.w,
				 height };
		sw_clip(ui, pill, radius) {
			sw_fill_argb(ui, fill, 0, level);
		}
	}
	sw_text_argb(ui, pill.x + (pill.w - sw_text_width(ui, text)) / 2,
		     pill.y + (pill.h - sw_text_height(ui)) / 2, text,
		     0xfffafafa);
}

static void draw(sw_ui *ui, void *data)
{
	struct battery *b = data;
	char percent[16];

	if (b->percent < 0) {
		snprintf(percent, sizeof percent, "no battery");
	} else {
		snprintf(percent, sizeof percent, "%d%%", b->percent);
	}

	sw_div(ui, sw_s.flex_row, sw_s.items.center) {
		sw_label(ui, "This laptop");
		swc_battery(ui, b->percent, b->charging);
		sw_label(ui, percent);
	}

	sw_div(ui, sw_s.flex_row, sw_s.items.center) {
		sw_label(ui, "Levels     ");
		swc_battery(ui, 100, false);
		swc_battery(ui, 67, false);
		swc_battery(ui, 25, false);
		swc_battery(ui, 10, false);
		swc_battery(ui, 40, true);
	}

	sw_div(ui, sw_s.flex_row, sw_s.items.center) {
		sw_label(ui, "Custom     ");
		clock_pill(ui, b->clock, b->percent, b->charging);
		clock_pill(ui, "12:34", 67, false);
		clock_pill(ui, "12:34", 20, false);
		clock_pill(ui, "12:34", 10, false);
	}
}

int main(void)
{
	struct battery battery = { .percent = -1 };
	sw_app app = {
		.name = "battery",
		.width = 420,
		.height = 128,
		.state = &battery,
		.draw = draw,
		.poll = poll,
		.poll_ms = 1000,
	};

	return sw_run(&app);
}
