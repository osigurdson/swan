#define _POSIX_C_SOURCE 200809L
#include "ui.h"
#include "stb_image.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

static bool tick(sw_io *io, void *state)
{
	(void)io;
	++*(int *)state;
	return false;
}

static void start(sw_io *io, void *state)
{
	(void)state;
	assert(sw_every(io, 1000, tick));
}

static void draw(sw_ui *ui, void *state)
{
	int ticks = *(int *)state;
	/* There is no desktop or clipboard here. */
	const sw_workspace *list;
	assert(sw_workspaces(ui, &list) == -1);
	assert(!*sw_active_title(ui) && !sw_copy(ui, "text"));
	sw_go_to_workspace(ui, 1);
	sw_div(ui, sw_s.flex_row, sw_s.p(1), sw_s.bg.primary, sw_s.rounded.md) {
		sw_space(ui, 30 + ticks, 17);
	}
	sw_space(ui, 10, 5);
}

static void check_shot(const char *path, int width, int height, int scale,
		       int ticks)
{
	int state = 0;
	sw_app app = { .width = width,
		       .height = height,
		       .draw = draw,
		       .state = &state,
		       .start = start };
	assert(sw_run(&app) == 0);
	assert(state == ticks);
	int w, h, channels;
	unsigned char *rgb = stbi_load(path, &w, &h, &channels, 3);
	assert(rgb);
	/* Root padding (16), row padding (8), root gap (8) and two spaces. */
	int logical_w = width ? width : 54 + ticks;
	int logical_h = height ? height : 54;
	assert(w == logical_w * scale && h == logical_h * scale);

	sw_ui ui;
	assert(ui_init(&ui, &app));
	ui.width = logical_w;
	ui.height = logical_h;
	ui_set_scale(&ui, scale * 120);
	uint32_t *pixels = malloc((size_t)w * h * sizeof *pixels);
	assert(pixels);
	ui_render(&ui, pixels, w, h);
	for (int i = 0; i < w * h; i++) {
		assert(rgb[3 * i] == (unsigned char)(pixels[i] >> 16));
		assert(rgb[3 * i + 1] == (unsigned char)(pixels[i] >> 8));
		assert(rgb[3 * i + 2] == (unsigned char)pixels[i]);
	}
	free(pixels);
	ui_free(&ui);
	stbi_image_free(rgb);
}

static bool step(void *state)
{
	return ++*(int *)state < 40;
}

static void draw_time(sw_ui *ui, void *state)
{
	(void)state;
	assert(sw_time(ui) == 0.5f);
	sw_space(ui, 10, 10);
}

/* A shot after some seconds has done their steps, until one said to stop. */
static void check_steps(int rate, int expected)
{
	int steps = 0;
	setenv("SWAN_SHOT_TIME", "0.5", 1);
	assert(sw_run(&(sw_app){ .draw = draw_time,
				 .state = &steps,
				 .step = step,
				 .steps_per_second = rate }) == 0);
	assert(steps == expected);
	unsetenv("SWAN_SHOT_TIME");
}

int main(int argc, char **argv)
{
	assert(sw_run(&(sw_app){ .draw = draw, .max_fps = -1 }) != 0);
	assert(sw_run(&(sw_app){ .draw = draw, .steps_per_second = 60 }) != 0);
	assert(argc == 2);
	setenv("WAYLAND_DISPLAY", "/nonexistent/swan-test", 1);
	setenv("SWAN_SHOT", argv[1], 1);
	unsetenv("SWAN_SHOT_SCALE");
	unsetenv("SWAN_SHOT_TICKS");
	unsetenv("SWAN_THEME");
	setenv("HOME", "/nonexistent", 1); /* nor the desktop's theme */
	unsetenv("XDG_STATE_HOME");
	unsetenv("SWAN_SHOT_TIME");
	check_steps(0, 30);
	check_steps(20, 10);
	check_steps(200, 40);
	check_shot(argv[1], 0, 0, 1, 1);
	check_shot(argv[1], 100, 0, 1, 1);
	setenv("SWAN_THEME", "light", 1);
	setenv("SWAN_SHOT_SCALE", "2", 1);
	setenv("SWAN_SHOT_TICKS", "3", 1);
	check_shot(argv[1], 0, 70, 2, 3);
	check_shot(argv[1], 120, 80, 2, 3);
	puts("shot-test: ok");
	return 0;
}
