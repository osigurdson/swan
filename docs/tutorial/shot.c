/* Stands in for swan.c: renders a tutorial app to raw pixels, without a
 * compositor, for the screenshots. SHOT_POLLS calls poll that many times.
 * SHOT_SIZE, such as 680x120, replaces the app's size. */
#define _POSIX_C_SOURCE 200809L
#include "ui.h"
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

int sw_run(const sw_app *app)
{
	sw_ui ui;
	const char *polls = getenv("SHOT_POLLS");
	int n = polls ? atoi(polls) : 1;

	for (int i = 0; app->poll && i < n; i++) {
		app->poll(app->state);
		nanosleep(&(struct timespec){ 0, 20000000 }, NULL);
	}
	if (!ui_init(&ui, app)) {
		return 1;
	}
	sw__fit(&ui);
	const char *size = getenv("SHOT_SIZE");
	if (size && *size)
		sscanf(size, "%dx%d", &ui.width, &ui.height);
	ui_set_scale(&ui, 360);
	int w = ui.width * 3, h = ui.height * 3;
	uint32_t *px = malloc(sizeof *px * (size_t)w * (size_t)h);
	ui_render_settled(&ui, px, w, h, NULL);
	/* Replay the book's search exercise using the real edit queue. */
	const char *search = getenv("SHOT_SEARCH");
	if (search && *search) {
		for (const char *p = "cal"; *p; p++)
			ui_edit(&ui, (struct edit_event){ .op = EDIT_INSERT,
							  .text = { *p } });
		ui_render_settled(&ui, px, w, h, NULL);
		ui_edit(&ui, (struct edit_event){ .op = EDIT_SUBMIT });
		ui_render_settled(&ui, px, w, h, NULL);
	}
	FILE *f = fopen(getenv("SHOT_OUT"), "wb");
	fprintf(f, "%d %d\n", w, h);
	fwrite(px, sizeof *px, (size_t)w * (size_t)h, f);
	fclose(f);
	free(px);
	ui_free(&ui);
	return 0;
}
