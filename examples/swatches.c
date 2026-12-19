/* Preview theme colours and switch themes at runtime. */
#include "swan.h"

struct state {
	int start;
};

static void draw(struct swan_ui *ui, void *data)
{
	struct state *s = data;
	swan_label(ui, "Theme studio", SWAN_TEXT_2XL, SWAN_FONT_BOLD);

	swan_row(ui) {
		enum swan_color roles[] = { SWAN_PRIMARY, SWAN_SECONDARY,
					    SWAN_ACCENT,  SWAN_SUCCESS,
					    SWAN_WARNING, SWAN_ERROR };
		for (int i = 0; i < 6; i++)
			swan_fill(ui, swan_space(ui, 50, 28), 6,
				  swan_color(ui, roles[i]));
	}
	for (int r = 0; r < 2; r++) {
		swan_row(ui) {
			for (int c = 0; c < 3; c++) {
				int id = s->start + 3 * r + c;
				const char *name = swan_theme_at(id);
				if (!name)
					continue;
				swan_key(ui, id)
				{
					if (swan_button(ui, name, SWAN_FLEX_1,
							SWAN_SM, SWAN_OUTLINE))
						swan_set_theme(ui, name);
				}
			}
		}
	}
	if (swan_button(ui, "Next page", SWAN_GHOST))
		s->start = swan_theme_at(s->start + 6) ? s->start + 6 : 0;
	swan_label(ui, swan_theme_name(ui), SWAN_TEXT_CENTER,
		   SWAN_TEXT(SWAN_MUTED));
}

int main(void)
{
	struct state state = { 0 };
	struct swan_app app = {
		.name = "swatches",
		.theme = "catppuccin",
		.width = 360,
		.height = 214,
		.draw = draw,
		.state = &state,
	};
	return swan_run(&app);
}
