/* A link-only client for make check. */
#include "swan.h"

static void draw(struct swan_ui *ui, void *state)
{
	(void)state;
	const float samples[] = { 0, 1, -1, 0 };
	swan_waveform(ui, samples, 4);
}

int main(void)
{
	const struct swan_app app = { .name = "waveform", .draw = draw };
	return swan_run(&app);
}
