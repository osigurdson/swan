/* A weekend packing list. Only the middle column scrolls. */
#include "swan.h"
#include <stdio.h>

static const struct {
	const char *title;
	const char *items[6];
} groups[] = {
	{ "Camp",
	  { "Tent", "Groundsheet", "Sleeping bag", "Sleeping pad",
	    "Camp pillow", "Headlamp" } },
	{ "Clothing",
	  { "Rain shell", "Warm layer", "Sun hat", "Dry socks", "Camp shoes",
	    "Gloves" } },
	{ "Kitchen", { "Stove", "Fuel", "Pot", "Mug", "Spoon", "Dish soap" } },
	{ "Food and water",
	  { "Breakfast", "Lunch", "Dinner", "Trail mix", "Water bottles",
	    "Water filter" } },
	{ "Trail",
	  { "Map", "Compass", "First aid kit", "Sunscreen", "Bug spray",
	    "Repair kit" } },
	{ "Before leaving",
	  { "Permit", "Keys", "Wallet", "Phone", "Power bank", "Trip plan" } },
};

enum { GROUPS = sizeof groups / sizeof *groups, TOTAL = GROUPS * 6 };

struct state {
	bool packed[TOTAL], remaining;
};

static void draw_item(struct swan_ui *ui, const char *name, bool *packed)
{
	swan_row(ui, SWAN_BG(SWAN_BASE_200), SWAN_ROUNDED_MD, SWAN_ITEMS_CENTER,
		 SWAN_PX(3), SWAN_PY(1.5)) {
		swan_label(ui, name,
			   SWAN_TEXT(*packed ? SWAN_MUTED : SWAN_BASE_CONTENT));
		swan_spacer(ui);
		if (swan_button(ui, *packed ? "Packed" : "Pack", SWAN_SM,
				SWAN_W(20),
				*packed ? SWAN_BG(SWAN_SUCCESS) : SWAN_OUTLINE))
			*packed = !*packed;
	}
}

static void draw_group(struct swan_ui *ui, struct state *s, int g)
{
	bool heading = true;
	for (int i = 0; i < 6; i++) {
		int k = 6 * g + i;
		if (s->remaining && s->packed[k])
			continue;
		if (heading) {
			swan_label(ui, groups[g].title, SWAN_FONT_BOLD,
				   SWAN_P(2), SWAN_TEXT(SWAN_PRIMARY));
			heading = false;
		}
		swan_key(ui, k)
		{
			draw_item(ui, groups[g].items[i], &s->packed[k]);
		}
	}
}

static void draw(struct swan_ui *ui, void *data)
{
	struct state *s = data;
	int done = 0;
	for (int i = 0; i < TOTAL; i++)
		done += s->packed[i];

	char count[48];
	snprintf(count, sizeof count, "%d / %d packed", done, TOTAL);
	swan_row(ui, SWAN_ITEMS_CENTER, SWAN_PX(2), SWAN_PY(1)) {
		swan_label(ui, "Weekend hike", SWAN_FONT_BOLD, SWAN_TEXT_XL);
		swan_spacer(ui);
		swan_label(ui, count, SWAN_TEXT(SWAN_MUTED));
	}
	swan_progress(ui, 100.f * done / TOTAL, SWAN_W_FULL,
		      SWAN_BG(SWAN_SUCCESS));

	swan_key(ui, s->remaining)
	{
		swan_col(ui, SWAN_OVERFLOW_Y_AUTO, SWAN_FLEX_1, SWAN_GAP(1)) {
			for (int g = 0; g < GROUPS; g++)
				draw_group(ui, s, g);
			if (done == TOTAL && s->remaining)
				swan_label(ui, "All packed!", SWAN_TEXT_CENTER,
					   SWAN_P(6));
		}
	}
	swan_row(ui, SWAN_ITEMS_CENTER, SWAN_PX(1)) {
		snprintf(count, sizeof count, "%d left", TOTAL - done);
		swan_label(ui, count, SWAN_TEXT(SWAN_MUTED));
		swan_spacer(ui);
		if (swan_button(ui, s->remaining ? "Show all" : "Hide packed"))
			s->remaining = !s->remaining;
	}
}

int main(void)
{
	struct state state = { .packed = { [0] = true,
					   [2] = true,
					   [3] = true,
					   [8] = true,
					   [11] = true,
					   [18] = true } };
	return swan_run(&(struct swan_app){ .name = "Packing list",
					    .width = 380,
					    .height = 492,
					    .draw = draw,
					    .state = &state });
}
