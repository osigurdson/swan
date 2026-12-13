#include "swan.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

/* Each physical column spans its samples' minimum and maximum. */
static void paint_waveform(const struct swan_canvas *canvas, const void *data,
			   size_t bytes)
{
	const float *pairs = data;
	int buckets = (int)(bytes / (2 * sizeof *pairs));
	int width = canvas->width;
	float half = canvas->height / 2.0f;
	swan_canvas_fill(canvas,
			 (struct swan_rect){ 0, canvas->height / 2, width, 1 },
			 (canvas->content & 0xffffff) | 0x33000000);
	if (!buckets) {
		return;
	}
	float prev_lo = 0, prev_hi = 0;
	bool have_prev = false;
	for (int x = 0; x < width; x++) {
		int b0 = (int)((long long)buckets * x / width);
		int b1 = (int)((long long)buckets * (x + 1) / width);
		b1 = b1 > b0 ? b1 : b0 + 1;
		float lo = 1, hi = -1;
		for (int b = b0; b < b1 && b < buckets; b++) {
			lo = pairs[b * 2] < lo ? pairs[b * 2] : lo;
			hi = pairs[b * 2 + 1] > hi ? pairs[b * 2 + 1] : hi;
		}
		if (hi < lo) {
			continue; /* no samples here */
		}
		/* Reach the previous column, so sparse samples draw a line. */
		float column_lo = lo, column_hi = hi;
		if (have_prev) {
			lo = prev_hi < lo ? prev_hi : lo;
			hi = prev_lo > hi ? prev_lo : hi;
		}
		prev_lo = column_lo;
		prev_hi = column_hi;
		have_prev = true;
		int top = (int)(half - hi * half + 0.5f);
		int bottom = (int)(half - lo * half + 0.5f);
		/* A sample at -1 belongs on the last row, inside the canvas. */
		if (top == canvas->height) {
			top--;
		}
		swan_canvas_fill(canvas,
				 (struct swan_rect){
					 x, top, 1,
					 bottom - top > 1 ? bottom - top : 1 },
				 canvas->color);
	}
}

/* Waveforms keep at most this many min/max pairs, however long the audio:
 * more than a column each at 2x on a wide window, and 16 KB to copy. */
enum { WAVE_BUCKETS = 2048 };

void swan_waveform_with(struct swan_ui *ui, const float *samples, int count,
			const struct swan_style *styles, int style_count)
{
	if (count < 0 || (count && !samples)) {
		fputs("swan_waveform: pass an array and its length\n", stderr);
		abort();
	}
	float pairs[2 * WAVE_BUCKETS];
	int buckets = count < WAVE_BUCKETS ? count : WAVE_BUCKETS;

	for (int b = 0; b < buckets; b++) {
		int from = (int)((long long)count * b / buckets);
		int to = (int)((long long)count * (b + 1) / buckets);
		float pair[2] = { 1, -1 };
		for (int i = from; i < to; i++) {
			float v = isfinite(samples[i]) ? samples[i] : 0;
			v = v < -1 ? -1 : v > 1 ? 1 : v;
			pair[0] = v < pair[0] ? v : pair[0];
			pair[1] = v > pair[1] ? v : pair[1];
		}
		pairs[2 * b] = pair[0];
		pairs[2 * b + 1] = pair[1];
	}
	struct swan_drawing drawing = { 160, 48, paint_waveform, pairs,
					(size_t)buckets * 2 * sizeof *pairs };
	swan_custom_with(ui, &drawing, styles, style_count);
}
