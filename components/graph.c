#include "swan.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static void paint_graph(const struct swan_canvas *canvas, const void *data,
			size_t bytes)
{
	const float *values = data;
	int count = (int)(bytes / sizeof *values);
	for (int i = 0; i < count; i++) {
		int x0 = (int)((long long)canvas->width * i / count);
		int x1 = (int)((long long)canvas->width * (i + 1) / count);
		float v = isfinite(values[i]) ? values[i] : 0;
		v = v < 0 ? 0 : v > 100 ? 100 : v;
		int h = (int)(canvas->height * v / 100 + 0.5f);
		if (x1 - x0 >= 3) {
			x1--; /* Leave a gap when there's room. */
		}
		if (h < 1) {
			h = 1;
		}
		swan_canvas_fill(canvas,
				 (struct swan_rect){ x0, canvas->height - h,
						     x1 - x0, h },
				 canvas->color);
	}
}

void swan_graph_with(struct swan_ui *ui, const float *values, int count,
		     const struct swan_style *styles, int style_count)
{
	if (count < 0 || (count && !values) ||
	    (size_t)count > SIZE_MAX / sizeof *values) {
		fputs("swan_graph: pass an array and its length\n", stderr);
		abort();
	}
	struct swan_drawing drawing = { 160, 48, paint_graph, values,
					(size_t)count * sizeof *values };
	swan_custom_with(ui, &drawing, styles, style_count);
}
