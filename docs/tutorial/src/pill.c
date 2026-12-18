/* Two components of our own: a fixed-size pill and a stretching marker bar. */
#include "swan.h"

struct pill {
	int percent; /* how full the pill is */
};

/* Fixed size: claim space, then draw inside it. */
static void clock_pill(struct swan_ui *ui, const char *text, int percent)
{
	struct swan_rect r = swan_space(ui, 72, 28);
	int height = r.h * percent / 100;

	swan_fill(ui, r, r.h / 2, swan_color(ui, SWAN_BASE_300));

	swan_clip_begin(ui, r, r.h / 2);
	swan_fill(ui,
		  (struct swan_rect){ r.x, r.y + r.h - height, r.w, height }, 0,
		  swan_color(ui, SWAN_NEUTRAL));
	swan_clip_end(ui);

	swan_text(ui, r.x + (r.w - swan_text_width(ui, text)) / 2,
		  r.y + (r.h - swan_text_height(ui)) / 2, text,
		  swan_color(ui, SWAN_BASE_CONTENT));
}

/* Any size: swan calls this after layout, in physical pixels. */
static void paint_marker(const struct swan_canvas *c, const void *data,
			 size_t bytes)
{
	const float *at = data; /* 0 to 1 */
	(void)bytes;
	int x = (int)(*at * (c->width - 4));

	swan_canvas_fill(c, (struct swan_rect){ 0, c->height / 2, c->width, 1 },
			 c->content);
	swan_canvas_fill(c, (struct swan_rect){ x, 0, 4, c->height }, c->color);
}

static void marker(struct swan_ui *ui, float at)
{
	struct swan_drawing drawing = {
		.width = 80,
		.height = 16,
		.paint = paint_marker,
		.data = &at, /* copied straight away, so a local is fine */
		.bytes = sizeof at,
	};

	swan_custom(ui, &drawing, SWAN_W_FULL, SWAN_BG(SWAN_PRIMARY));
}

static void draw(struct swan_ui *ui, void *data)
{
	struct pill *p = data;

	swan_row(ui, SWAN_ITEMS_CENTER) {
		clock_pill(ui, "14:05", p->percent);
		if (swan_button(ui, "-", SWAN_SM) && p->percent >= 10) {
			p->percent -= 10;
		}
		if (swan_button(ui, "+", SWAN_SM) && p->percent <= 90) {
			p->percent += 10;
		}
	}
	marker(ui, p->percent / 100.0f);
}

int main(void)
{
	struct pill pill = { .percent = 60 };
	struct swan_app app = {
		.name = "pill",
		.width = 260,
		.height = 76,
		.state = &pill,
		.draw = draw,
	};

	return swan_run(&app);
}
