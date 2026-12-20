/* CPU usage sampled ten times a second (poll_ms = 100), drawn as a scrolling
 * graph. The graph is a custom component built from swan_space and swan_fill. */
#include "swan.h"
#include "swan-system.h"
#include <stdio.h>
#include <string.h>

#define SAMPLES 64

struct cpu {
	struct swansys_cpu counters;
	float history[SAMPLES]; /* 0..1, oldest first */
	unsigned long count; /* samples taken */
};

/* Every 100 ms: take a sample and scroll the history. */
static bool poll(void *data)
{
	struct cpu *cpu = data;
	if (!swansys_read_cpu(&cpu->counters) || !cpu->counters.ready)
		return false;
	float usage = cpu->counters.percent / 100;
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

	if (cpu->count)
		snprintf(text, sizeof text, "CPU %5.1f%%   sample %lu",
			 cpu->history[SAMPLES - 1] * 100, cpu->count);
	else
		strcpy(text, "CPU   Sampling...");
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
