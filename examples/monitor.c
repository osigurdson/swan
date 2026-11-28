/* A small system monitor: CPU and memory, and a minute of CPU history.
 *
 * poll reads /proc once a second; draw only shows the state. Try it in
 * another theme: SWAN_THEME=light swan run monitor */
#include "swan.h"
#include <stdio.h>
#include <string.h>

#define HISTORY 60

struct monitor {
	float cpu, mem; /* percent */
	char cpu_text[16], mem_text[32];
	float history[HISTORY]; /* percent, oldest first */
	unsigned long long busy, total; /* last /proc/stat reading */
	bool paused;
};

static bool read_cpu(unsigned long long *busy, unsigned long long *total)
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

/* MemTotal and MemAvailable, in kB. */
static bool read_memory(unsigned long *total, unsigned long *available)
{
	FILE *f = fopen("/proc/meminfo", "r");
	char line[128];

	*total = *available = 0;
	if (!f) {
		return false;
	}
	while (fgets(line, sizeof line, f)) {
		sscanf(line, "MemTotal: %lu kB", total);
		sscanf(line, "MemAvailable: %lu kB", available);
	}
	fclose(f);
	return *total > 0;
}

static bool poll(void *data)
{
	struct monitor *m = data;
	unsigned long long busy, total;
	unsigned long mem_total, mem_available;

	if (m->paused) {
		return false;
	}
	if (read_cpu(&busy, &total)) {
		if (m->total && total > m->total) {
			m->cpu = 100.0f * (float)(busy - m->busy) /
				 (float)(total - m->total);
		}
		m->busy = busy;
		m->total = total;
	}
	if (read_memory(&mem_total, &mem_available)) {
		unsigned long used = mem_total - mem_available;
		m->mem = 100.0f * (float)used / (float)mem_total;
		snprintf(m->mem_text, sizeof m->mem_text, "%.1f / %.1f GB",
			 used / 1048576.0, mem_total / 1048576.0);
	}
	snprintf(m->cpu_text, sizeof m->cpu_text, "%.0f%%", m->cpu);
	memmove(m->history, m->history + 1,
		sizeof m->history - sizeof m->history[0]);
	m->history[HISTORY - 1] = m->cpu;
	return true;
}

/* A card: name and value on top, a bar underneath. */
static void meter(struct swan_ui *ui, const char *name, float percent,
		  const char *value)
{
	swan_col_begin(ui, SWAN_FLEX_1, SWAN_P(12), SWAN_BG(SWAN_BASE_200),
		       SWAN_ROUNDED(8));
	swan_row_begin(ui, SWAN_W_FULL, SWAN_JUSTIFY_BETWEEN);
	swan_label(ui, name, SWAN_BOLD);
	swan_label(ui, value, SWAN_TEXT(SWAN_MUTED));
	swan_row_end(ui);
	swan_progress(ui, percent, SWAN_W_FULL,
		      SWAN_BG(percent > 85 ? SWAN_ERROR : SWAN_PRIMARY));
	swan_col_end(ui);
}

static void draw(struct swan_ui *ui, void *data)
{
	struct monitor *m = data;

	swan_row_begin(ui, SWAN_W_FULL);
	swan_label(ui, "System", SWAN_TEXT_LG, SWAN_BOLD);
	swan_spacer(ui);
	if (swan_button(ui, m->paused ? "Resume" : "Pause", SWAN_GHOST,
			SWAN_SM)) {
		m->paused = !m->paused;
	}
	swan_row_end(ui);

	swan_row_begin(ui, SWAN_W_FULL);
	meter(ui, "CPU", m->cpu, m->cpu_text);
	meter(ui, "Memory", m->mem, m->mem_text);
	swan_row_end(ui);

	swan_col_begin(ui, SWAN_W_FULL, SWAN_GROW(1), SWAN_P(12),
		       SWAN_BG(SWAN_BASE_200), SWAN_ROUNDED(8));
	swan_label(ui, "CPU, last minute", SWAN_TEXT(SWAN_MUTED), SWAN_TEXT_SM);
	swan_graph(ui, m->history, HISTORY, SWAN_W_FULL, SWAN_GROW(1),
		   SWAN_BG(SWAN_PRIMARY));
	swan_col_end(ui);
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
