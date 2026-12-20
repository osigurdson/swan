#include "swan.h"
#include "swan-system.h"
#include <stdio.h>

struct readings {
	struct swansys_cpu cpu;
	struct swansys_memory ram;
	bool have_ram;
};

static bool poll(void *data)
{
	struct readings *r = data;
	swansys_read_cpu(&r->cpu);
	r->have_ram = swansys_read_memory(&r->ram);
	return true;
}

static void draw(struct swan_ui *ui, void *data)
{
	struct readings *r = data;
	char cpu[24] = "CPU --", ram[24] = "RAM --";
	if (r->cpu.ready)
		snprintf(cpu, sizeof cpu, "CPU %.0f%%", r->cpu.percent);
	if (r->have_ram)
		snprintf(ram, sizeof ram, "RAM %.0f%%", r->ram.percent);
	swan_row(ui, SWAN_W_FULL, SWAN_JUSTIFY_BETWEEN) {
		swan_label(ui, cpu, SWAN_TEXT(SWAN_PRIMARY));
		swan_label(ui, ram, SWAN_TEXT(SWAN_ACCENT));
	}
}

int main(void)
{
	struct readings state = { 0 };
	struct swan_app app = {
		.name = "readings", .width = 180, .height = 36,
		.state = &state, .draw = draw,
		.poll = poll, .poll_ms = 1000,
	};
	return swan_run(&app);
}
