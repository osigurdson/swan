/* A small system monitor: CPU and memory, and a minute of CPU history.
 *
 * poll reads /proc once a second; draw only shows the state. Try it in
 * another theme: SWAN_THEME=light swan run monitor */
#include "swan.h"
#include "swan-system.h"
#include <stdio.h>
#include <string.h>

#define HISTORY 60

struct monitor {
	float cpu, mem; /* percent */
	char cpu_text[16], mem_text[32];
	float history[HISTORY]; /* percent, oldest first */
	struct swansys_cpu counters;
	bool paused;
};

static bool poll(void *data)
{
	struct monitor *m = data;
	if (m->paused)
		return false;
	if (swansys_read_cpu(&m->counters) && m->counters.ready) {
		m->cpu = m->counters.percent;
		snprintf(m->cpu_text, sizeof m->cpu_text, "%.0f%%", m->cpu);
	} else {
		m->cpu = 0;
		strcpy(m->cpu_text, "--");
	}
	struct swansys_memory mem;
	if (swansys_read_memory(&mem)) {
		m->mem = mem.percent;
		snprintf(m->mem_text, sizeof m->mem_text, "%.1f / %.1f GiB",
			 mem.used_kib / 1048576.0, mem.total_kib / 1048576.0);
	} else {
		m->mem = 0;
		strcpy(m->mem_text, "--");
	}
	memmove(m->history, m->history + 1,
		sizeof m->history - sizeof m->history[0]);
	m->history[HISTORY - 1] = m->cpu;
	return true;
}

/* A card: name and value on top, a bar underneath. */
static void meter(struct swan_ui *ui, const char *name, float percent,
		  const char *value)
{
	swan_col(ui, SWAN_FLEX_1, SWAN_P(3), SWAN_BG(SWAN_BASE_200),
		 SWAN_ROUNDED_LG) {
		swan_row(ui, SWAN_W_FULL, SWAN_JUSTIFY_BETWEEN) {
			swan_label(ui, name, SWAN_FONT_BOLD);
			swan_label(ui, value, SWAN_TEXT(SWAN_MUTED));
		}
		swan_progress(ui, percent, SWAN_W_FULL,
			      SWAN_BG(percent > 85 ? SWAN_ERROR :
						     SWAN_PRIMARY));
	}
}

static void draw(struct swan_ui *ui, void *data)
{
	struct monitor *m = data;

	swan_row(ui, SWAN_ITEMS_CENTER, SWAN_W_FULL) {
		swan_label(ui, "System", SWAN_TEXT_LG, SWAN_FONT_BOLD);
		swan_spacer(ui);
		if (swan_button(ui, m->paused ? "Resume" : "Pause", SWAN_GHOST,
				SWAN_SM)) {
			m->paused = !m->paused;
		}
	}

	swan_row(ui, SWAN_W_FULL) {
		meter(ui, "CPU", m->cpu, m->cpu_text);
		meter(ui, "Memory", m->mem, m->mem_text);
	}

	swan_col(ui, SWAN_W_FULL, SWAN_GROW(1), SWAN_P(3),
		 SWAN_BG(SWAN_BASE_200), SWAN_ROUNDED_LG) {
		swan_label(ui, "CPU, last minute", SWAN_TEXT(SWAN_MUTED),
			   SWAN_TEXT_XS);
		swan_graph(ui, m->history, HISTORY, SWAN_W_FULL, SWAN_GROW(1),
			   SWAN_BG(SWAN_PRIMARY));
	}
}

int main(void)
{
	struct monitor monitor = { 0 };
	struct swan_app app = {
		.name = "monitor",
		.width = 420,
		.height = 260,
		.state = &monitor,
		.draw = draw,
		.poll = poll,
		.poll_ms = 1000,
	};

	return swan_run(&app);
}
