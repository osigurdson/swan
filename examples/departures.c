/* Keep a selection attached to its route as the board rotates. */
#include "swan.h"
#include <stdio.h>

struct state {
	int first, watch;
};
/* Simulate a departure every three seconds. */
static bool tick(void *data)
{
	struct state *s = data;
	s->first = (s->first + 1) % 4;
	return true;
}
static void draw(struct swan_ui *ui, void *data)
{
	struct state *s = data;
	swan_label(ui, "East station", SWAN_TEXT_2XL, SWAN_FONT_BOLD);

	const char *route[] = { "Harbour", "Market", "University", "Stadium" };
	for (int i = 0; i < 4; i++) {
		int id = (s->first + i) % 4;
		char label[64];
		snprintf(label, sizeof label, "%02d   %s", id + 10, route[id]);
		swan_key(ui, id)
		{
			swan_row(ui, SWAN_ITEMS_CENTER, SWAN_BG(SWAN_BASE_200),
				 SWAN_P_PX(5), SWAN_ROUNDED_LG) {
				swan_label(ui, label, SWAN_FONT_BOLD);
				swan_spacer(ui);
				swan_label(ui, i ? "Later" : "Now",
					   SWAN_TEXT(i ? SWAN_MUTED :
							 SWAN_SUCCESS));
				if (swan_button(ui,
						id == s->watch ? "Watching" :
								 "Watch",
						SWAN_W(22.5), SWAN_SM,
						SWAN_BG(id == s->watch ?
								SWAN_ACCENT :
								SWAN_PRIMARY)))
					s->watch = id == s->watch ? -1 : id;
			}
		}
	}
}

int main(void)
{
	struct state state = { .watch = 2 };
	struct swan_app app = {
		.name = "departures",
		.theme = "tokyo-night",
		.width = 360,
		.height = 218,
		.draw = draw,
		.state = &state,
		.poll = tick,
		.poll_ms = 3000,
	};
	return swan_run(&app);
}
