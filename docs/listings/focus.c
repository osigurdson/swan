/* A focus timer: 25 minutes of work, then a break. */
#include "swan.h"
#include <stdio.h>
#include <time.h>

#define WORK (25 * 60)

struct focus {
	bool running;
	int left; /* seconds */
	int sessions;
	time_t last;
};

static bool poll(void *data)
{
	struct focus *f = data;
	time_t now = time(NULL);

	if (!f->running || now == f->last) {
		f->last = now;
		return false;
	}
	f->left -= (int)(now - f->last);
	f->last = now;
	if (f->left <= 0) {
		f->running = false;
		f->left = WORK;
		f->sessions++;
	}
	return true;
}

static void draw(struct swan_ui *ui, void *data)
{
	struct focus *f = data;
	char clock[16], done[32];

	snprintf(clock, sizeof clock, "%02d:%02d", f->left / 60, f->left % 60);
	snprintf(done, sizeof done, "%d done today", f->sessions);

	swan_row(ui, SWAN_ITEMS_CENTER, SWAN_W_FULL) {
		swan_label(ui, "Focus", SWAN_TEXT_LG, SWAN_FONT_BOLD);
		swan_spacer(ui);
		swan_label(ui, done, SWAN_TEXT(SWAN_MUTED));
	}

	swan_col(ui, SWAN_W_FULL, SWAN_GROW(1), SWAN_P(4), SWAN_CENTER,
		 SWAN_BG(SWAN_BASE_200), SWAN_ROUNDED_XL) {
		swan_label(ui, clock, SWAN_TEXT_2XL, SWAN_FONT_BOLD);
		swan_progress(ui, 100.0f * (WORK - f->left) / WORK, SWAN_W(55),
			      SWAN_BG(SWAN_ACCENT));
	}

	swan_row(ui, SWAN_W_FULL, SWAN_JUSTIFY_END) {
		if (swan_button(ui, "Reset", SWAN_GHOST)) {
			f->running = false;
			f->left = WORK;
		}
		if (swan_button(ui, f->running ? "Pause" : "Start",
				SWAN_BG(SWAN_PRIMARY))) {
			f->running = !f->running;
			f->last = time(NULL);
		}
	}
}

int main(void)
{
	struct focus focus = { .left = WORK - 7 * 60 - 18, .sessions = 3 };
	struct swan_app app = {
		.name = "focus",
		.width = 320,
		.height = 220,
		.state = &focus,
		.draw = draw,
		.poll = poll,
		.poll_ms = 250,
	};

	return swan_run(&app);
}
