/* Stands in for swan.c: renders a tutorial app to raw pixels, without a
 * compositor, for the screenshots. SHOT_TICKS runs its timers that many times.
 * SHOT_SIZE, such as 680x120, replaces the app's size. SHOT_MOUSE, such as
 * 60x20, is where the mouse is, and SHOT_CLICK is clicked before it leaves. */
#define _POSIX_C_SOURCE 200809L
#include "io.h"
#include "ui.h"
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

/* There is no screen to dock to. */
void sw_dock(sw_io *io, sw_dock_place place) {
    (void)io;
    (void)place;
}

int sw_run(const sw_app *app) {
    sw_ui ui;
    const char *ticks = getenv("SHOT_TICKS");
    int n = ticks ? atoi(ticks) : 1;
    struct io_loop loop = { 0 };
    sw_io io = { .loop = &loop, .state = app->state };

    if (app->start) {
        app->start(&io, app->state);
    }
    for (int i = 0; app->start && i < n; i++) {
        io_tick(&loop);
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
    const char *mouse = getenv("SHOT_MOUSE");
    float x, y;
    if (mouse && sscanf(mouse, "%fx%f", &x, &y) == 2) {
        ui.pointer_inside = true;
        ui_move(&ui, x, y);
        ui_render_settled(&ui, px, w, h, NULL);
    }
    const char *click = getenv("SHOT_CLICK");
    if (click && sscanf(click, "%fx%f", &x, &y) == 2) {
        ui.pointer_inside = true;
        ui_move(&ui, x, y);
        ui_press(&ui, ui_widget_at(&ui, x, y));
        ui_render_settled(&ui, px, w, h, NULL);
        ui_release(&ui, ui_widget_at(&ui, x, y), 1000);
        ui_render_settled(&ui, px, w, h, NULL);
        ui.pointer_inside = false;
        ui_render_settled(&ui, px, w, h, NULL);
    }
    /* Replay the book's search exercise using the real edit queue. */
    const char *search = getenv("SHOT_SEARCH");
    if (search && *search) {
        for (const char *p = "cal"; *p; p++)
            ui_edit(&ui,
                    (struct edit_event){ .op = EDIT_INSERT, .text = { *p } });
        ui_render_settled(&ui, px, w, h, NULL);
        ui_edit(&ui, (struct edit_event){ .op = EDIT_SUBMIT });
        ui_render_settled(&ui, px, w, h, NULL);
    }
    FILE *f = fopen(getenv("SHOT_OUT"), "wb");
    fprintf(f, "%d %d\n", w, h);
    fwrite(px, sizeof *px, (size_t)w * (size_t)h, f);
    fclose(f);
    free(px);
    io_loop_close(&loop);
    ui_free(&ui);
    return 0;
}
