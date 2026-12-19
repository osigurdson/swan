/* Theme roles, and buttons that cycle through the built-in themes. */
#include "swan.h"

#include <string.h>

static void swatch(struct swan_ui *ui, const char *name, enum swan_color color)
{
	swan_label(ui, name, SWAN_FLEX_1, SWAN_PY(2), SWAN_BG(color),
		   SWAN_ROUNDED_MD, SWAN_TEXT_CENTER, SWAN_TEXT_XS);
}

static void draw(struct swan_ui *ui, void *data)
{
	(void)data;
	const char *name = swan_theme_name(ui);
	int current = 0, count = 0;
	while (swan_theme_at(count)) {
		if (strcmp(name, swan_theme_at(count)) == 0)
			current = count;
		count++;
	}

	swan_row(ui) {
		swatch(ui, "primary", SWAN_PRIMARY);
		swatch(ui, "secondary", SWAN_SECONDARY);
		swatch(ui, "accent", SWAN_ACCENT);
		swatch(ui, "neutral", SWAN_NEUTRAL);
	}
	swan_row(ui) {
		swatch(ui, "info", SWAN_INFO);
		swatch(ui, "success", SWAN_SUCCESS);
		swatch(ui, "warning", SWAN_WARNING);
		swatch(ui, "error", SWAN_ERROR);
	}
	swan_row(ui, SWAN_ITEMS_CENTER) {
		swan_label(ui, name, SWAN_FONT_BOLD);
		swan_spacer(ui);
		if (swan_button(ui, "Prev", SWAN_SM, SWAN_OUTLINE))
			swan_set_theme(ui, swan_theme_at((current + count - 1) %
							 count));
		if (swan_button(ui, "Next", SWAN_SM))
			swan_set_theme(ui,
				       swan_theme_at((current + 1) % count));
	}
}

int main(void)
{
	struct swan_app app = {
		.name = "themes",
		.width = 400,
		.height = 128,
		.theme = "dark",
		.draw = draw,
	};

	return swan_run(&app);
}
