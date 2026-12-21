/* Leaving a row early: close it first, or the close is skipped. */
#include "swan.h"
#include <stdbool.h>
#include <stdio.h>

struct inbox {
	int unread;
	bool empty;
};

static void draw(struct swan_ui *ui, void *data)
{
	struct inbox *box = data;
	char text[32];

	swan_row(ui, SWAN_ITEMS_CENTER, SWAN_BG(SWAN_BASE_200), SWAN_P(1),
		 SWAN_ROUNDED_MD) {
		swan_label(ui, "Inbox", SWAN_FONT_BOLD);
		if (box->empty) {
			swan_row_end(ui);
			return;
		}
		swan_spacer(ui);
		snprintf(text, sizeof text, "%d unread", box->unread);
		swan_label(ui, text, SWAN_TEXT(SWAN_MUTED));
	}
}

int main(void)
{
	struct inbox box = { .unread = 3, .empty = true };
	struct swan_app app = {
		.name = "layout-early",
		.width = 320,
		.height = 80,
		.state = &box,
		.draw = draw,
	};

	return swan_run(&app);
}
