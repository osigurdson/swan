/* CPU usage sampled ten times a second (poll_ms = 100), drawn as a scrolling
 * graph. The graph is a custom component built from swan_space and swan_fill. */
#include "swan.h"
#include <stdio.h>
#include <string.h>

#define SAMPLES 64

struct cpu {
	unsigned long long busy, total; /* last /proc/stat reading */
	float history[SAMPLES]; /* 0..1, oldest first */
	unsigned long count; /* samples taken */
};

static bool read_stat(unsigned long long *busy, unsigned long long *total)
{
	unsigned long long v[8] = { 0 };
	FILE *f = fopen("/proc/stat", "r");
	int n = 0;

	if (f) {
		n = fscanf(f, "cpu %llu %llu %llu %llu %llu %llu %llu %llu",
			   &v[0], &v[1], &v[2], &v[3], &v[4], &v[5], &v[6],
			   &v[7]);
		fclose(f);
	}
	if (n < 4) {
		return false;
	}
	*total = 0;
	for (int i = 0; i < 8; i++) {
		*total += v[i];
	}
	*busy = *total - v[3] - v[4]; /* everything but idle and iowait */
	return true;
}

/* Every 100 ms: take a sample and scroll the history. Always a change. */
static bool poll(void *data)
{
	struct cpu *cpu = data;
	unsigned long long busy, total;

	if (!read_stat(&busy, &total)) {
		return false;
	}
	float usage = 0;
	if (cpu->total && total > cpu->total) {
		usage = (float)(busy - cpu->busy) / (float)(total - cpu->total);
	}
	cpu->busy = busy;
	cpu->total = total;
	memmove(cpu->history, cpu->history + 1,
		sizeof cpu->history - sizeof cpu->history[0]);
	cpu->history[SAMPLES - 1] = usage;
	cpu->count++;
	return true;
}

/* A custom component: a bar per sample, newest on the right. */
static void graph(struct swan_ui *ui, const float *history, int count)
{
	enum { BAR = 4, GAP = 1, HEIGHT = 64 };
	struct swan_rect r = swan_space(ui, count * (BAR + GAP) + 8, HEIGHT);

	swan_fill(ui, r, 8, 0xff2c2c32);
	for (int i = 0; i < count; i++) {
		int h = (int)(history[i] * (HEIGHT - 8) + 0.5f);
		if (h < 1) {
			h = 1;
		}
		uint32_t colour = history[i] > 0.8f ? 0xffe06c75 :
				  history[i] > 0.5f ? 0xffe5c07b :
						      0xff8fbcbb;
		swan_fill(ui,
			  (struct swan_rect){ r.x + 4 + i * (BAR + GAP),
					      r.y + r.h - 4 - h, BAR, h },
			  1, colour);
	}
}

static void draw(struct swan_ui *ui, void *data)
{
	struct cpu *cpu = data;
	char text[48];

	snprintf(text, sizeof text, "CPU %5.1f%%   sample %lu",
		 cpu->history[SAMPLES - 1] * 100, cpu->count);
	swan_label(ui, text);
	graph(ui, cpu->history, SAMPLES);
}

int main(void)
{
	struct cpu cpu = { 0 };
	struct swan_app app = {
		.name = "cpu",
		.width = 360,
		.height = 128,
		.state = &cpu,
		.draw = draw,
		.poll = poll,
		.poll_ms = 100,
	};

	return swan_run(&app);
}
