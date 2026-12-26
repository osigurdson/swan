/* Theme roles, and buttons that cycle through the built-in themes. */
#include "swan.h"

#include <string.h>

static void swatch(sw_ui *ui, const char *name, sw_color color)
{
	sw_label(ui, name, sw_s.flex_1, sw_s.py(2), sw_s.bg_color(color),
		 sw_s.rounded.md, sw_s.text.center, sw_s.text.xs);
}

static void draw(sw_ui *ui, void *data)
{
	(void)data;
	const char *name = sw_theme_name(ui);
	int current = 0, count = 0;
	while (sw_theme_at(count)) {
		if (strcmp(name, sw_theme_at(count)) == 0)
			current = count;
		count++;
	}

	sw_div(ui, sw_s.flex_row) {
		swatch(ui, "primary", sw_c.primary);
		swatch(ui, "secondary", sw_c.secondary);
		swatch(ui, "accent", sw_c.accent);
		swatch(ui, "neutral", sw_c.neutral);
	}
	sw_div(ui, sw_s.flex_row) {
		swatch(ui, "info", sw_c.info);
		swatch(ui, "success", sw_c.success);
		swatch(ui, "warning", sw_c.warning);
		swatch(ui, "error", sw_c.error);
	}
	sw_div(ui, sw_s.flex_row, sw_s.items.center) {
		sw_label(ui, name, sw_s.font.bold);
		sw_spacer(ui);
		if (sw_btn(ui, "Prev", sw_s.sm, sw_s.outline))
			sw_set_theme(
				ui, sw_theme_at((current + count - 1) % count));
		if (sw_btn(ui, "Next", sw_s.sm))
			sw_set_theme(ui, sw_theme_at((current + 1) % count));
	}
}

int main(void)
{
	sw_app app = {
		.name = "themes",
		.width = 400,
		.height = 128,
		.theme = "dark",
		.draw = draw,
	};

	return sw_run(&app);
}
