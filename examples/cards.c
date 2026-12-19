/* Reveal and grade a flashcard, then restart the quiz. */
#include "swan.h"
#include <stdio.h>

struct state {
	int index, known;
	bool reveal;
};

static void draw(struct swan_ui *ui, void *data)
{
	struct state *s = data;
	swan_label(ui, "Capital cities", SWAN_TEXT_2XL, SWAN_FONT_BOLD);

	const char *country[] = { "Peru", "Finland", "Kenya", "Japan" };
	const char *city[] = { "Lima", "Helsinki", "Nairobi", "Tokyo" };
	swan_progress(ui, 25.0f * s->index, SWAN_W_FULL);
	if (s->index == 4) {
		char text[32];
		snprintf(text, sizeof text, "%d of 4 recalled", s->known);
		swan_label(ui, text, SWAN_TEXT_LG);
		if (swan_button(ui, "Try again"))
			*s = (struct state){ 0 };
		return;
	}
	swan_key(ui, s->index)
	{
		swan_col(ui, SWAN_CENTER, SWAN_H(23), SWAN_BG(SWAN_BASE_200),
			 SWAN_ROUNDED_XL) {
			swan_label(ui, country[s->index], SWAN_TEXT_2XL);
			if (s->reveal)
				swan_label(ui, city[s->index],
					   SWAN_TEXT(SWAN_ACCENT),
					   SWAN_TEXT_LG);
		}
		if (!s->reveal) {
			if (swan_button(ui, "Show answer"))
				s->reveal = true;
		} else {
			swan_row(ui) {
				bool missed = swan_button(ui, "Missed",
							  SWAN_FLEX_1,
							  SWAN_OUTLINE);
				bool known =
					swan_button(ui, "Got it", SWAN_FLEX_1);
				if (missed || known) {
					s->known += known;
					s->index++;
					s->reveal = false;
				}
			}
		}
	}
}

int main(void)
{
	struct state state = { 0 };
	struct swan_app app = {
		.name = "cards",
		.theme = "rose-pine",
		.width = 360,
		.height = 208,
		.draw = draw,
		.state = &state,
	};
	return swan_run(&app);
}
