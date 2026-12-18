/* A fast counter beside a part of the window that rarely changes. */
#include "swan.h"
#include <stdio.h>

struct cache {
	unsigned ticks;
	int level;
	uint32_t ticks_version, level_version; /* bump when contents change */
};

static bool poll(void *data)
{
	struct cache *c = data;

	c->ticks++;
	c->ticks_version++;
	return true;
}

static void draw(struct swan_ui *ui, void *data)
{
	struct cache *c = data;
	char ticks[32], level[32];

	snprintf(ticks, sizeof ticks, "tick %u", c->ticks);
	snprintf(level, sizeof level, "level %d%%", c->level);

	swan_col(ui, SWAN_CACHE(c->level_version), SWAN_P(8),
		 SWAN_BG(SWAN_BASE_200)) {
		swan_label(ui, level);
		swan_progress(ui, c->level, SWAN_W_FULL);
		if (swan_button(ui, "Raise", SWAN_SM)) {
			c->level = (c->level + 10) % 110;
			c->level_version++;
		}
	}
	swan_row(ui, SWAN_CACHE(c->ticks_version), SWAN_P(8),
		 SWAN_BG(SWAN_BASE_200)) {
		swan_label(ui, ticks);
	}
}

int main(void)
{
	struct cache cache = { .level = 40 };
	struct swan_app app = {
		.name = "cache",
		.width = 280,
		.height = 160,
		.state = &cache,
		.draw = draw,
		.poll = poll,
		.poll_ms = 100,
	};

	return swan_run(&app);
}
