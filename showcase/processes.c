/* Linux process monitor. Sample /proc in poll and render a sortable table. */
#define _POSIX_C_SOURCE 200809L
#include <errno.h>
#include <unistd.h>
#include "swan.h"
#include <dirent.h>
#include <stdlib.h>
#include <strings.h>
#include <stdio.h>
#include <string.h>
#include <sys/sysinfo.h>
#include <sys/times.h>

enum { SAMPLES = 60, PSS_INTERVAL = 5 };
struct metric {
	float history[SAMPLES];
	char value[24], detail[80];
};
struct process {
	char pid[16], name[64];
	unsigned long pss;
	bool has_pss;
	unsigned pss_age;
	unsigned long long ticks, start;
	double cpu;
	bool valid;
};
enum order { SAVED_ORDER, PSS_FIRST, CPU_FIRST };
struct state {
	enum order order, compare_order;
	struct process *list;
	clock_t sampled;
	unsigned pss_phase;
	size_t count, capacity, page;
	char query[64];
	char (*names)[64];
	size_t saved;
	char path[4096];
	const char *error;
	bool comparing, dirty, save_failed;
	bool incomplete, divide_cpu;
	int cores;
	struct metric cpu, memory;
	unsigned long long busy, total;
	char uptime[64], load[64];
};

static void record_sample(struct metric *m, float percent)
{
	memmove(m->history, m->history + 1, (SAMPLES - 1) * sizeof(float));
	m->history[SAMPLES - 1] = percent;
	snprintf(m->value, sizeof m->value, "%.1f%%", percent);
}

static void read_cpu(struct state *s)
{
	FILE *f = fopen("/proc/stat", "r");
	unsigned long long user, nice, system, idle, wait, irq, soft, steal;
	int fields = f ? fscanf(f,
				"cpu %llu %llu %llu %llu %llu %llu %llu %llu",
				&user, &nice, &system, &idle, &wait, &irq,
				&soft, &steal) :
			 0;
	if (f)
		fclose(f);
	struct metric *m = &s->cpu;
	if (fields != 8) {
		s->total = 0;
		strcpy(m->value, "--");
		strcpy(m->detail, "CPU counters unavailable");
		return;
	}
	/* Guest ticks are already included in user and nice. */
	unsigned long long busy = user + nice + system + irq + soft + steal;
	unsigned long long total = busy + idle + wait;
	if (s->total && total > s->total && busy >= s->busy &&
	    busy - s->busy <= total - s->total) {
		record_sample(m, 100.0 * (busy - s->busy) / (total - s->total));
		strcpy(m->detail, "All logical CPUs");
	} else {
		strcpy(m->value, "--");
		strcpy(m->detail, "Sampling...");
	}
	s->busy = busy;
	s->total = total;
}

static void read_memory(struct metric *m)
{
	FILE *f = fopen("/proc/meminfo", "r");
	char line[256];
	unsigned long total = 0, available = 0;
	bool found = false;
	if (f) {
		while (fgets(line, sizeof line, f)) {
			if (sscanf(line, "MemAvailable: %lu", &available) == 1)
				found = true;
			else if (!total)
				sscanf(line, "MemTotal: %lu", &total);
			if (total && found)
				break;
		}
		fclose(f);
	}
	if (!total || !found || available > total) {
		strcpy(m->value, "--");
		strcpy(m->detail, "Memory unavailable");
		return;
	}
	record_sample(m, 100.0 * (total - available) / total);
	snprintf(m->detail, sizeof m->detail, "%.2f / %.2f GiB",
		 (total - available) / 1048576.0, total / 1048576.0);
}

static int by_pss(const void *a, const void *b)
{
	const struct process *x = a, *y = b;
	if (x->has_pss != y->has_pss)
		return x->has_pss ? -1 : 1;
	if (x->has_pss && x->pss != y->pss)
		return x->pss > y->pss ? -1 : 1;
	int name = strcmp(x->name, y->name);
	return name ? name : strcmp(x->pid, y->pid);
}

static int by_cpu(const void *a, const void *b)
{
	const struct process *x = a, *y = b;
	if (x->cpu != y->cpu)
		return x->cpu > y->cpu ? -1 : 1;
	return by_pss(a, b);
}

static void sort_rows(struct process *rows, size_t count, enum order order)
{
	if (count > 1 && order != SAVED_ORDER)
		qsort(rows, count, sizeof *rows,
		      order == CPU_FIRST ? by_cpu : by_pss);
}

static int by_pid(const void *a, const void *b)
{
	const struct process *x = a, *y = b;
	return strcmp(x->pid, y->pid);
}

static bool read_stat(struct process *p)
{
	char path[64], buf[1024];
	snprintf(path, sizeof path, "/proc/%s/stat", p->pid);
	FILE *f = fopen(path, "r");
	if (!f)
		return false;
	size_t n = fread(buf, 1, sizeof buf - 1, f);
	fclose(f);
	buf[n] = 0;
	// The command in field 2 can itself contain spaces, newlines and ')'.
	char *begin = strchr(buf, '('), *end = strrchr(buf, ')');
	if (!begin || !end || end <= begin + 1)
		return false;
	// Preserve the escaping used by /proc/PID/status and saved comparisons.
	size_t len = 0;
	for (char *c = begin + 1; c < end && len + 2 < sizeof p->name; c++) {
		if (*c == '\n' || *c == '\\')
			p->name[len++] = '\\';
		p->name[len++] = *c == '\n' ? 'n' : *c;
	}
	p->name[len] = 0;
	unsigned long long user, system;
	if (sscanf(end + 1,
		   "%*s %*s %*s %*s %*s %*s %*s %*s %*s %*s %*s "
		   "%llu %llu %*s %*s %*s %*s %*s %*s %llu",
		   &user, &system, &p->start) != 3)
		return false;
	p->ticks = user + system;
	return true;
}

static double cpu_percent(const struct process *p, const struct process *old,
			  double elapsed)
{
	if (!old || !old->valid || p->start != old->start ||
	    p->ticks < old->ticks || elapsed <= 0)
		return -1;
	return 100.0 * (p->ticks - old->ticks) / elapsed;
}

// Access to smaps_rollup can be restricted even when status is readable.
static bool read_pss(const char *pid, unsigned long *kib)
{
	char path[64], line[256];
	snprintf(path, sizeof path, "/proc/%s/smaps_rollup", pid);
	FILE *f = fopen(path, "r");
	if (!f)
		return false;
	bool found = false;
	while (fgets(line, sizeof line, f)) {
		if (sscanf(line, "Pss: %lu", kib) == 1) {
			found = true;
			break;
		}
	}
	fclose(f);
	return found;
}

static bool matches(const struct process *p, const char *query)
{
	if (strstr(p->pid, query))
		return true;
	for (const char *c = p->name; *c; c++)
		if (!strncasecmp(c, query, strlen(query)))
			return true;
	return false;
}

static size_t lookup(const struct state *s, const char *name)
{
	for (size_t i = 0; i < s->saved; i++)
		if (!strcmp(s->names[i], name))
			return i;
	return s->saved;
}

// Walking a process's page tables dominates polling time. Stagger full-list
// reads by PID, but refresh focused results on every poll. Expire hidden
// readings and never reuse a sample after PID reuse.
static void update_pss(const struct state *s, struct process *p,
		       const struct process *old)
{
	bool focused = s->comparing || s->query[0];
	bool visible = s->comparing ? lookup(s, p->name) < s->saved :
				      matches(p, s->query);
	bool cached = old && old->valid && old->start == p->start &&
		      old->pss_age < PSS_INTERVAL - 1;
	if (visible &&
	    (focused || !cached ||
	     strtoul(p->pid, NULL, 10) % PSS_INTERVAL == s->pss_phase)) {
		p->has_pss = read_pss(p->pid, &p->pss);
		p->pss_age = 0;
	} else if (cached) {
		p->has_pss = old->has_pss;
		p->pss = old->pss;
		p->pss_age = old->pss_age + 1;
	} else {
		p->has_pss = false;
		p->pss_age = PSS_INTERVAL;
	}
}

static void read_processes(struct state *s)
{
	DIR *dir = opendir("/proc");
	// times() and /proc process counters use the same clock tick unit.
	struct tms unused;
	clock_t now = times(&unused);
	double elapsed =
		now == -1 || s->sampled == -1 ? 0 : (double)now - s->sampled;
	s->sampled = now;
	size_t count = s->count;
	struct process *previous = s->list;
	if (count)
		qsort(previous, count, sizeof *previous, by_pid);
	s->list = NULL;
	s->capacity = 0;
	s->count = 0;
	s->incomplete = !dir;
	if (!dir) {
		free(previous);
		return;
	}
	struct dirent *entry;
	while ((entry = readdir(dir))) {
		if (entry->d_name[0] < '0' || entry->d_name[0] > '9')
			continue;
		struct process p = { 0 };
		if (strlen(entry->d_name) >= sizeof p.pid)
			continue;
		strcpy(p.pid, entry->d_name);
		if (!read_stat(&p))
			continue;
		p.valid = true;
		const struct process *old =
			count ? bsearch(&p, previous, count, sizeof p, by_pid) :
				NULL;
		update_pss(s, &p, old);
		p.cpu = cpu_percent(&p, old, elapsed);
		if (s->count == s->capacity) {
			size_t cap = s->capacity ? 2 * s->capacity : 128;
			struct process *next = realloc(s->list, cap * sizeof p);
			if (!next) {
				s->incomplete = true;
				break;
			}
			s->list = next;
			s->capacity = cap;
		}
		s->list[s->count++] = p;
	}
	closedir(dir);
	s->pss_phase = (s->pss_phase + 1) % PSS_INTERVAL;
	free(previous);
	sort_rows(s->list, s->count, s->order);
}

static void toggle_name(struct state *s, const char *name)
{
	size_t i = lookup(s, name);
	if (i < s->saved) {
		s->saved--;
		memmove(s->names + i, s->names + i + 1,
			(s->saved - i) * sizeof *s->names);
	} else {
		void *names = realloc(s->names, (i + 1) * sizeof *s->names);
		if (!names) {
			s->error = "Out of memory";
			return;
		}
		s->names = names;
		strcpy(s->names[s->saved++], name);
	}
	s->dirty = true;
}

static void load_names(struct state *s)
{
	const char *home = getenv("HOME");
	if (!home || !*home ||
	    snprintf(s->path, sizeof s->path, "%s/.swan-monitor-compare",
		     home) >= (int)sizeof s->path) {
		s->error = "No save path";
		return;
	}
	FILE *file = fopen(s->path, "r");
	if (!file) {
		if (errno != ENOENT)
			s->error = "Cannot read list";
		return;
	}
	char line[66];
	while (fgets(line, sizeof line, file)) {
		line[strcspn(line, "\r\n")] = 0;
		if (strlen(line) >= sizeof *s->names) {
			s->error = "Invalid list";
			break;
		}
		if (*line && lookup(s, line) == s->saved)
			toggle_name(s, line);
		if (s->error)
			break;
	}
	if (ferror(file))
		s->error = "Cannot read list";
	fclose(file);
	s->dirty = false;
}

static void save_names(struct state *s)
{
	if (!s->dirty || s->error)
		return;
	char tmp[sizeof s->path + 16];
	snprintf(tmp, sizeof tmp, "%s.XXXXXX", s->path);
	int fd = mkstemp(tmp);
	if (fd < 0) {
		s->save_failed = true;
		return;
	}
	bool ok = true;
	for (size_t i = 0; i < s->saved; i++)
		if (dprintf(fd, "%s\n", s->names[i]) < 0) {
			ok = false;
			break;
		}
	if (close(fd))
		ok = false;
	if (!ok || rename(tmp, s->path)) {
		unlink(tmp);
		s->save_failed = true;
		return;
	}
	s->save_failed = s->dirty = false;
}

// Sum exact process-name matches. An incomplete CPU or PSS sum would
// understate the total, so leave that column unavailable instead.
static struct process combined(const struct state *s, const char *name)
{
	struct process row = { .has_pss = true };
	strcpy(row.name, name);
	size_t n = 0;
	for (size_t i = 0; i < s->count; i++) {
		const struct process *p = &s->list[i];
		if (strcmp(p->name, name))
			continue;
		n++;
		row.has_pss &= p->has_pss;
		row.pss += p->pss;
		row.cpu = row.cpu < 0 || p->cpu < 0 ? -1 : row.cpu + p->cpu;
	}
	snprintf(row.pid, sizeof row.pid, "%u", (unsigned)n);
	if (!n && s->incomplete)
		strcpy(row.pid, "--");
	if (!n) {
		row.has_pss = false;
		row.cpu = -1;
	}
	return row;
}

static double displayed_cpu(const struct state *s, double cpu)
{
	return s->divide_cpu && s->cores > 1 ? cpu / s->cores : cpu;
}

static void sort_header(struct swan_ui *ui, struct state *s, enum order column,
			const char *label, int width)
{
	enum order *order = s->comparing ? &s->compare_order : &s->order;
	bool selected = *order == column;
	if (swan_button(ui, label, SWAN_SM, SWAN_W_PX(width),
			selected ? SWAN_BG(SWAN_PRIMARY) : SWAN_OUTLINE)) {
		*order = selected && s->comparing ? SAVED_ORDER : column;
		s->page = 0;
		if (!s->comparing)
			sort_rows(s->list, s->count, *order);
	}
}

static bool process_row(struct swan_ui *ui, struct state *s,
			const struct process *p)
{
	bool narrow = swan_window_rect(ui).w < 500;
	int cpu_width = narrow ? 56 : 84, pss_width = narrow ? 80 : 102,
	    action = narrow ? 38 : 72;
	bool clicked = false;
	char pss[32] = "--", cpu[32] = "--";
	if (p && p->cpu >= 0)
		snprintf(cpu, sizeof cpu, "%.1f", displayed_cpu(s, p->cpu));
	if (p && p->has_pss)
		snprintf(pss, sizeof pss, "%.1f", p->pss / 1024.0);
	enum swan_color color = p ? SWAN_BASE_CONTENT : SWAN_MUTED;
	swan_row(ui, SWAN_ITEMS_CENTER, SWAN_H(6.5)) {
		swan_label(ui,
			   p		? p->pid :
			   s->comparing ? "Count" :
					  "PID",
			   SWAN_W_PX(narrow ? 46 : 66), SWAN_TEXT_XS,
			   SWAN_TEXT(color));
		swan_label(ui, p ? p->name : "Process", SWAN_FLEX_1,
			   SWAN_TEXT_XS, SWAN_TEXT(color));
		if (p) {
			swan_label(ui, cpu, SWAN_W_PX(cpu_width),
				   SWAN_TEXT_RIGHT, SWAN_TEXT_XS,
				   SWAN_TEXT(color));
			swan_label(ui, pss, SWAN_W_PX(pss_width),
				   SWAN_TEXT_RIGHT, SWAN_TEXT_XS,
				   SWAN_TEXT(color));
		} else {
			sort_header(ui, s, CPU_FIRST, "CPU %", cpu_width);
			sort_header(ui, s, PSS_FIRST, "PSS (MiB)", pss_width);
		}
		if (!p)
			swan_label(ui, narrow ? "List" : "Compare",
				   SWAN_TEXT_XS, SWAN_W_PX(action),
				   SWAN_TEXT(SWAN_MUTED));
		else {
			bool saved = lookup(s, p->name) < s->saved;
			clicked = swan_button(
				ui,
				narrow ? (saved ? "-" : "+") :
					 (saved ? "Remove" : "Add"),
				SWAN_SM, SWAN_W_PX(action),
				saved ? SWAN_BG(SWAN_PRIMARY) : SWAN_OUTLINE);
		}
	}
	return clicked;
}

// Key the button by app name in Compare and by PID in the live table.
static uint64_t row_key(const struct process *p, bool comparing)
{
	if (!comparing)
		return strtoull(p->pid, NULL, 10);
	uint64_t key = 1;
	for (const unsigned char *c = (const unsigned char *)p->name; *c; c++)
		key = key * 131 + *c;
	return key | (UINT64_C(1) << 63);
}

static void processes(struct swan_ui *ui, struct state *s, int per_page)
{
	bool narrow = swan_window_rect(ui).w < 500;
	swan_col(ui, SWAN_BG(SWAN_BASE_200), SWAN_ROUNDED_XL, SWAN_P(3),
		 SWAN_GAP(1)) {
		swan_row(ui, SWAN_ITEMS_CENTER) {
			if (s->comparing) {
				swan_label(ui, "Compare", SWAN_FONT_BOLD);
				if (!narrow)
					swan_label(ui, "Totals by process name",
						   SWAN_TEXT_XS,
						   SWAN_TEXT(SWAN_MUTED));
				swan_spacer(ui);
			} else {
				if (!narrow)
					swan_label(ui, "Processes",
						   SWAN_FONT_BOLD);
				if (swan_input(ui, s->query, sizeof s->query,
					       SWAN_FLEX_1))
					s->page = 0;
				if (swan_button(ui, "Clear", SWAN_SM,
						SWAN_GHOST)) {
					s->query[0] = 0;
					s->page = 0;
				}
			}
			if (swan_button(ui,
					narrow ? (s->divide_cpu ? "All CPUs" :
								  "Per core") :
					s->divide_cpu ? "Divide by cores: On" :
							"Divide by cores: Off",
					SWAN_SM,
					s->divide_cpu ? SWAN_BG(SWAN_PRIMARY) :
							SWAN_OUTLINE))
				s->divide_cpu = !s->divide_cpu;
		}
		size_t count = s->comparing ? s->saved : 0;
		if (!s->comparing)
			for (size_t i = 0; i < s->count; i++)
				if (matches(&s->list[i], s->query))
					count++;
		size_t last = count ? (count - 1) / per_page : 0;
		if (s->page > last)
			s->page = last;
		process_row(ui, s, NULL);
		struct process *rows = s->list;
		if (s->comparing && count) {
			rows = calloc(count, sizeof *rows);
			if (rows) {
				for (size_t i = 0; i < count; i++)
					rows[i] = combined(s, s->names[i]);
				sort_rows(rows, count, s->compare_order);
			}
		}
		char toggle[64] = { 0 };
		swan_col(ui, SWAN_H_PX(per_page * 26), SWAN_GAP(0)) {
			if (s->comparing && count && !rows)
				swan_label(ui, "Out of memory");
			else if (!count)
				swan_label(
					ui,
					s->comparing ?
						"Use Add in Processes to save apps here." :
					s->incomplete ?
						"Process list unavailable" :
						"No matching processes",
					SWAN_TEXT_XS);
			size_t skip = s->page * per_page, shown = 0;
			size_t limit = s->comparing ? s->saved : s->count;
			for (size_t i = 0;
			     rows && i < limit && shown < (size_t)per_page;
			     i++) {
				if (!s->comparing &&
				    !matches(&s->list[i], s->query))
					continue;
				if (skip) {
					skip--;
					continue;
				}
				const struct process *p = &rows[i];
				swan_key(ui, row_key(p, s->comparing))
				{
					if (process_row(ui, s, p))
						strcpy(toggle, p->name);
				}
				shown++;
			}
		}
		if (s->comparing && count)
			free(rows);
		if (*toggle)
			toggle_name(s, toggle);
		char summary[96];
		if (narrow)
			snprintf(summary, sizeof summary, "%zu / %zu",
				 s->page + 1, last + 1);
		else if (s->comparing)
			snprintf(summary, sizeof summary,
				 "%zu saved%s   Page %zu / %zu", s->saved,
				 s->incomplete ? " (partial)" : "", s->page + 1,
				 last + 1);
		else
			snprintf(summary, sizeof summary,
				 "%zu of %zu%s   Page %zu / %zu", count,
				 s->count, s->incomplete ? " (partial)" : "",
				 s->page + 1, last + 1);
		swan_row(ui, SWAN_ITEMS_CENTER) {
			swan_label(ui,
				   s->error	  ? s->error :
				   s->save_failed ? "Save failed" :
						    summary,
				   SWAN_TEXT_XS, SWAN_TEXT(SWAN_MUTED));
			swan_spacer(ui);
			char mode[48];
			snprintf(mode, sizeof mode, "Compare (%zu)", s->saved);
			if (swan_button(ui,
					s->comparing ? "All processes" : mode,
					SWAN_SM, SWAN_BG(SWAN_PRIMARY))) {
				s->comparing = !s->comparing;
				s->page = 0;
			}
			if (swan_button(ui, "Back", SWAN_SM, SWAN_OUTLINE) &&
			    s->page)
				s->page--;
			if (swan_button(ui, "More", SWAN_SM) && s->page < last)
				s->page++;
		}
	}
}

static bool sample(void *data)
{
	struct state *s = data;
	save_names(s);
	read_cpu(s);
	s->cores = get_nprocs();
	read_processes(s);
	read_memory(&s->memory);
	struct sysinfo info;
	if (sysinfo(&info) == 0) {
		long minutes = info.uptime / 60;
		snprintf(s->uptime, sizeof s->uptime, "%ldd %ldh %ldm",
			 minutes / 1440, minutes / 60 % 24, minutes % 60);
		snprintf(s->load, sizeof s->load, "%.2f",
			 info.loads[0] / (double)(1 << SI_LOAD_SHIFT));
	} else {
		strcpy(s->uptime, "--");
		strcpy(s->load, "--");
	}
	return true;
}

struct dots {
	uint32_t track;
	float values[SAMPLES];
};

// Same physical dot size and spacing as the DAW's SWAN_DOTTED waveform.
static void paint_dots(const struct swan_canvas *canvas, const void *data,
		       size_t bytes)
{
	const struct dots *dots = data;
	enum { DOT = 2, PITCH = 3 };
	int cols = (canvas->width + 1) / PITCH,
	    rows = (canvas->height + 1) / PITCH;
	int left = (canvas->width - cols * PITCH + 1) / 2;
	int top = (canvas->height - rows * PITCH + 1) / 2;
	(void)bytes;
	for (int x = 0; x < cols; x++) {
		float value = dots->values[x * SAMPLES / cols];
		int level = (int)(value * rows / 100 + 0.5f);
		if (value > 0 && level == 0)
			level = 1;
		for (int y = 0; y < rows; y++) {
			bool lit = y >= rows - level;
			swan_canvas_fill(canvas,
					 (struct swan_rect){ left + x * PITCH,
							     top + y * PITCH,
							     DOT, DOT },
					 lit ? canvas->color : dots->track);
		}
	}
}

static void chart(struct swan_ui *ui, const char *name, const struct metric *m,
		  enum swan_color color)
{
	swan_col(ui, SWAN_FLEX_1, SWAN_P(3.5), SWAN_BG(SWAN_BASE_200),
		 SWAN_ROUNDED_XL) {
		swan_row(ui, SWAN_ITEMS_CENTER) {
			swan_label(ui, name, SWAN_FONT_BOLD, SWAN_TEXT_LG);
			if (swan_window_rect(ui).w >= 420)
				swan_label(ui, m->detail, SWAN_TEXT_XS,
					   SWAN_TEXT(SWAN_MUTED));
			swan_spacer(ui);
			swan_label(ui, m->value, SWAN_TEXT_2XL, SWAN_FONT_BOLD,
				   SWAN_TEXT(color));
		}
		struct dots dots = { .track = swan_color(ui, SWAN_BASE_300) };
		memcpy(dots.values, m->history, sizeof dots.values);
		struct swan_drawing graph = { 160, 48, paint_dots, &dots,
					      sizeof dots };
		swan_custom(ui, &graph, SWAN_W_FULL, SWAN_FLEX_1,
			    SWAN_BG(color));
	}
}

static void theme_controls(struct swan_ui *ui)
{
	const char *name = swan_theme_name(ui);
	int current = -1, count = 0;
	for (const char *item; (item = swan_theme_at(count)); count++)
		if (strcmp(item, name) == 0)
			current = count;
	if (!count)
		return;

	swan_spacer(ui);
	swan_row(ui, SWAN_ITEMS_CENTER, SWAN_BG(SWAN_BASE_200), SWAN_ROUNDED_LG,
		 SWAN_P_PX(5)) {
		swan_label(ui, "Theme", SWAN_TEXT_XS, SWAN_TEXT(SWAN_MUTED));
		swan_label(ui, name, SWAN_FONT_BOLD);
		swan_spacer(ui);
		if (swan_button(ui, "Prev", SWAN_SM, SWAN_OUTLINE))
			swan_set_theme(ui, swan_theme_at(current <= 0 ?
								 count - 1 :
								 current - 1));
		if (swan_button(ui, "Next", SWAN_SM))
			swan_set_theme(ui,
				       swan_theme_at((current + 1) % count));
	}
}
static void draw(struct swan_ui *ui, void *data)
{
	struct state *s = data;
	struct swan_rect window = swan_window_rect(ui);
	bool compact = window.h < 600;
	if (compact) {
		swan_row(ui, SWAN_BG(SWAN_BASE_200), SWAN_ROUNDED_LG, SWAN_P(2),
			 SWAN_ITEMS_CENTER) {
			swan_label(ui, "CPU", SWAN_FONT_BOLD);
			swan_label(ui, s->cpu.value, SWAN_TEXT(SWAN_PRIMARY),
				   SWAN_FONT_BOLD);
			swan_spacer(ui);
			swan_label(ui, "Memory", SWAN_FONT_BOLD);
			swan_label(ui, s->memory.value, SWAN_TEXT(SWAN_ACCENT),
				   SWAN_FONT_BOLD);
		}
	} else {
		swan_row(ui, SWAN_ITEMS_CENTER) {
			swan_label(ui, "System monitor", SWAN_TEXT_2XL,
				   SWAN_FONT_BOLD);
			swan_spacer(ui);
			swan_label(ui,
				   window.w < 420 ? "60 s" : "Last 60 seconds",
				   SWAN_TEXT_XS, SWAN_TEXT(SWAN_MUTED));
		}
		chart(ui, "CPU", &s->cpu, SWAN_PRIMARY);
		chart(ui, "Memory", &s->memory, SWAN_ACCENT);
	}
	bool details = window.h >= 410 && window.w >= 400;
	if (details)
		swan_row(ui, SWAN_ITEMS_CENTER) {
			swan_label(ui, "Uptime", SWAN_TEXT(SWAN_MUTED));
			swan_label(ui, s->uptime, SWAN_FONT_BOLD);
			swan_spacer(ui);
			swan_label(ui, "Load (1 min)", SWAN_TEXT(SWAN_MUTED));
			swan_label(ui, s->load, SWAN_FONT_BOLD);
		}
	// Reserve room for the summary, controls, footer and root padding.
	int per_page = compact ? (window.h - 230 - (details ? 28 : 0)) / 26 : 6;
	if (per_page < 1)
		per_page = 1;
	processes(ui, s, per_page);
	if (compact)
		swan_spacer(ui);
	swan_col(ui, SWAN_H(8.5), SWAN_GAP(0)) {
		theme_controls(ui);
	}
}

int main(void)
{
	struct state state = { .order = PSS_FIRST };
	struct swan_app app = {
		.name = "processes",
		.width = 660,
		.height = 700,
		.state = &state,
		.draw = draw,
		.poll = sample,
		.poll_ms = 1000,
		.theme = "catppuccin",
	};
	load_names(&state);
	int result = swan_run(&app);
	save_names(&state);
	if (state.dirty)
		fprintf(stderr, "Could not save compare list\n");
	free(state.names);
	free(state.list);
	return result;
}
