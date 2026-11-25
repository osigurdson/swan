/* A ready-made component. Shipped components live in components/ and are
 * built with only include/ visible, like an app, so each one uses only the
 * public API and doubles as an example of building your own. */
#include "swan.h"

void ui_battery(struct ui *ui, int percent, bool charging)
{
	enum {
		WIDTH = 30,
		BODY_W = 27,
		BODY_H = 14,
		NUB_W = 3,
		NUB_H = 6,
		INSET = 2
	};
	struct ui_rect space = ui_space(ui, WIDTH, UI_ROW_HEIGHT);
	int top = space.y + (space.h - BODY_H) / 2;
	struct ui_rect body = { space.x, top, BODY_W, BODY_H };
	struct ui_rect nub = { space.x + BODY_W, top + (BODY_H - NUB_H) / 2,
			       NUB_W, NUB_H };
	uint32_t fill = 0xffe0e2e8;

	if (percent < 0) {
		percent = 0;
	} else if (percent > 100) {
		percent = 100;
	}
	if (charging) {
		fill = 0xffa6e3a1;
	} else if (percent < 15) {
		fill = 0xffe06c75;
	} else if (percent < 30) {
		fill = 0xffe5c07b;
	}

	/* A faint body, so the empty part shows on any background. */
	ui_fill(ui, body, 3, 0x50e0e2e8);
	ui_fill(ui, nub, 1, 0x50e0e2e8);

	int inner_w = BODY_W - 2 * INSET;
	int level_w = (inner_w * percent + 50) / 100;
	if (percent > 0 && level_w < 2) {
		level_w = 2; /* keep a sliver visible above 0% */
	}
	if (level_w > 0) {
		ui_fill(ui,
			(struct ui_rect){ body.x + INSET, body.y + INSET,
					  level_w, BODY_H - 2 * INSET },
			2, fill);
	}
}
