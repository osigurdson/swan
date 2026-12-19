/* Type immediately to filter the towns. Press Enter to pick the first
 * match, or click a result. */
#include "swan.h"
#include <ctype.h>

struct search {
	char query[80];
	const char *picked;
};

static bool matches(const char *name, const char *query)
{
	for (; *name; name++) {
		int i = 0;
		while (query[i] && tolower((unsigned char)query[i]) ==
					   tolower((unsigned char)name[i]))
			i++;
		if (!query[i])
			return true;
	}
	return false;
}

static void draw(struct swan_ui *ui, void *data)
{
	static const char *const places[] = {
		"Banff", "Calgary", "Canmore", "Edmonton", "Jasper", "Red Deer"
	};
	struct search *s = data;
	swan_row(ui, SWAN_ITEMS_CENTER) {
		swan_label(ui, "Find a town", SWAN_TEXT_LG, SWAN_FONT_BOLD);
		swan_spacer(ui);
		if (s->query[0] &&
		    swan_button(ui, "Clear", SWAN_SM, SWAN_GHOST)) {
			s->query[0] = 0;
			s->picked = NULL;
		}
	}
	if (swan_input(ui, s->query, sizeof s->query, SWAN_W_FULL,
		       SWAN_AUTOFOCUS))
		s->picked = NULL;
	bool enter = swan_input_submitted(ui);
	int found = 0;
	for (size_t i = 0; i < sizeof places / sizeof places[0]; i++) {
		if (!matches(places[i], s->query))
			continue;
		swan_key(ui, i)
		{
			if (swan_button(ui, places[i], SWAN_SM, SWAN_TEXT_LEFT,
					SWAN_BG(SWAN_BASE_200)) ||
			    (enter && !found))
				s->picked = places[i];
		}
		found++;
	}
	swan_label(ui,
		   !found    ? "No matches" :
		   s->picked ? s->picked :
			       "Enter picks the first match",
		   SWAN_TEXT(s->picked ? SWAN_PRIMARY : SWAN_MUTED));
}

int main(void)
{
	struct search state = { 0 };
	struct swan_app app = { .name = "search",
				.width = 360,
				.height = 310,
				.state = &state,
				.draw = draw };
	return swan_run(&app);
}
