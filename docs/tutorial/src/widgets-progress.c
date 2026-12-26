/* Progress bars in three sizes. */
#include "swan.h"

static void draw(sw_ui *ui, void *data)
{
	(void)data;

	sw_progress(ui, 35, sw_s.sm, sw_s.w_full);
	sw_progress(ui, 60, sw_s.w_full);
	sw_progress(ui, 85, sw_s.lg, sw_s.w_full, sw_s.bg.warning);
}

int main(void)
{
	sw_app app = {
		.name = "widgets-progress",
		.width = 320,
		.height = 60,
		.draw = draw,
	};

	return sw_run(&app);
}
