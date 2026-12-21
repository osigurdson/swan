/* The three shipped components: battery, graph and waveform. */
#include "swan.h"
#include <math.h>

#define BARS 24
#define SAMPLES 800

struct readings {
	float history[BARS]; /* 0 to 100 */
	float wave[SAMPLES]; /* -1 to 1 */
};

static void draw(struct swan_ui *ui, void *data)
{
	struct readings *r = data;

	swan_row(ui, SWAN_ITEMS_CENTER) {
		swan_battery(ui, 80, false);
		swan_battery(ui, 22, false);
		swan_battery(ui, 9, false);
		swan_battery(ui, 50, true);
	}
	swan_row(ui) {
		swan_graph(ui, r->history, BARS, SWAN_FLEX_1, SWAN_H(12));
		swan_waveform(ui, r->wave, SAMPLES, SWAN_FLEX_1, SWAN_H(12),
			      SWAN_BG(SWAN_ACCENT));
	}
	swan_waveform(ui, r->wave, SAMPLES, SWAN_DOTTED, SWAN_FILLED,
		      SWAN_W_FULL, SWAN_H(12));
}

int main(void)
{
	static struct readings state;

	for (int i = 0; i < BARS; i++)
		state.history[i] = 50 + 45 * sinf(i * 0.45f);
	for (int i = 0; i < SAMPLES; i++)
		state.wave[i] = sinf(i * 0.09f) * sinf(i * 0.008f);

	struct swan_app app = {
		.name = "widgets-components",
		.width = 440,
		.height = 148,
		.state = &state,
		.draw = draw,
	};

	return swan_run(&app);
}
