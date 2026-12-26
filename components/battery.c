/* A ready-made component. Shipped components live in components/ and are
 * built with only include/ visible, like an app, so each one uses only the
 * public API and doubles as an example of building your own. */
#include "swan.h"

void swc_battery(sw_ui *ui, int percent, bool charging)
{
	enum {
		WIDTH = 30,
		BODY_W = 27,
		BODY_H = 14,
		NUB_W = 3,
		NUB_H = 6,
		INSET = 2
	};
	sw_rect space = sw_space(ui, WIDTH, BODY_H);
	int top = space.y;
	sw_rect body = { space.x, top, BODY_W, BODY_H };
	sw_rect nub = { space.x + BODY_W, top + (BODY_H - NUB_H) / 2, NUB_W,
			NUB_H };
	sw_color fill = sw_c.base_content;

	if (percent < 0) {
		percent = 0;
	} else if (percent > 100) {
		percent = 100;
	}
	if (charging) {
		fill = sw_c.success;
	} else if (percent < 15) {
		fill = sw_c.error;
	} else if (percent < 30) {
		fill = sw_c.warning;
	}

	/* A faint body, so the empty part shows on any background. */
	uint32_t faint = (sw_argb(ui, sw_c.base_content) & 0xffffff) |
			 0x50000000;
	sw_fill_argb(ui, body, 3, faint);
	sw_fill_argb(ui, nub, 1, faint);

	int inner_w = BODY_W - 2 * INSET;
	int level_w = (inner_w * percent + 50) / 100;
	if (percent > 0 && level_w < 2) {
		level_w = 2; /* keep a sliver visible above 0% */
	}
	if (level_w > 0) {
		sw_fill(ui,
			(sw_rect){ body.x + INSET, body.y + INSET, level_w,
				   BODY_H - 2 * INSET },
			2, fill);
	}
	sw_space_end(ui);
}
