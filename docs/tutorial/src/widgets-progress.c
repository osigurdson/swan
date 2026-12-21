/* Progress bars in three sizes. */
#include "swan.h"

static void draw(struct swan_ui *ui, void *data)
{
	(void)data;

	swan_progress(ui, 35, SWAN_SM, SWAN_W_FULL);
	swan_progress(ui, 60, SWAN_W_FULL);
	swan_progress(ui, 85, SWAN_LG, SWAN_W_FULL, SWAN_BG(SWAN_WARNING));
}

int main(void)
{
	struct swan_app app = {
		.name = "widgets-progress",
		.width = 320,
		.height = 60,
		.draw = draw,
	};

	return swan_run(&app);
}
