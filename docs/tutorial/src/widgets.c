/* Buttons, progress bars and the three shipped components. */
#include "swan.h"
#include <math.h>

#define BARS 24
#define SAMPLES 800

struct widgets {
	float history[BARS]; /* 0 to 100 */
	float wave[SAMPLES]; /* -1 to 1 */
};

static void draw(struct swan_ui *ui, void *data)
{
	struct widgets *w = data;

	swan_row(ui, SWAN_ITEMS_CENTER) {
		swan_button(ui, "Small", SWAN_SM, SWAN_BG(SWAN_PRIMARY));
		swan_button(ui, "Default", SWAN_BG(SWAN_SECONDARY));
		swan_button(ui, "Large", SWAN_LG, SWAN_BG(SWAN_ACCENT));
		swan_button(ui, "Outline", SWAN_OUTLINE);
		swan_button(ui, "Ghost", SWAN_GHOST);
	}
	swan_progress(ui, 35, SWAN_SM, SWAN_W_FULL);
	swan_progress(ui, 60, SWAN_W_FULL);
	swan_progress(ui, 85, SWAN_LG, SWAN_W_FULL, SWAN_BG(SWAN_WARNING));

	swan_row(ui, SWAN_ITEMS_CENTER) {
		swan_battery(ui, 80, false);
		swan_battery(ui, 22, false);
		swan_battery(ui, 9, false);
		swan_battery(ui, 50, true);
	}
	swan_row(ui) {
		swan_graph(ui, w->history, BARS, SWAN_FLEX_1, SWAN_H(48));
		swan_waveform(ui, w->wave, SAMPLES, SWAN_FLEX_1, SWAN_H(48),
			      SWAN_BG(SWAN_ACCENT));
	}
	swan_waveform(ui, w->wave, SAMPLES, SWAN_DOTTED, SWAN_FILLED,
		      SWAN_W_FULL, SWAN_H(48));
}

int main(void)
{
	static struct widgets state;

	for (int i = 0; i < BARS; i++) {
		state.history[i] = 50 + 45 * sinf(i * 0.45f);
	}
	for (int i = 0; i < SAMPLES; i++) {
		state.wave[i] = sinf(i * 0.09f) * sinf(i * 0.008f);
	}

	struct swan_app app = {
		.name = "widgets",
		.width = 440,
		.height = 280,
		.state = &state,
		.draw = draw,
	};

	return swan_run(&app);
}
