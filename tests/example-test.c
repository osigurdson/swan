/* Linked with an example in place of the window: sw_run renders the app's
 * first frame and compares it against tests/golden/example-NAME.png. start
 * isn't called, so examples that read the system still render the same.
 *
 * SWAN_GOLDEN_DIR and SWAN_OUT_DIR say where the images go. */
#define _POSIX_C_SOURCE 200809L
#include "golden.h"
#include "ui.h"
#include <stdio.h>
#include <stdlib.h>

int sw_run(const sw_app *app) {
    const char *golden_dir = getenv("SWAN_GOLDEN_DIR");
    const char *out_dir = getenv("SWAN_OUT_DIR");
    sw_ui ui;
    char name[128];

    if (!golden_dir || !out_dir) {
        fprintf(stderr, "example-test: set SWAN_GOLDEN_DIR and SWAN_OUT_DIR\n");
        return 2;
    }
    unsetenv("SWAN_THEME");
    setenv("HOME", "/nonexistent", 1); /* nor the desktop's theme */
    unsetenv("XDG_STATE_HOME");
    if (!ui_init(&ui, app)) {
        return 1;
    }
    sw__fit(&ui);
    uint32_t *pixels =
        malloc(sizeof *pixels * (size_t)ui.width * (size_t)ui.height);
    if (!pixels) {
        return 1;
    }
    ui_render(&ui, pixels, ui.width, ui.height);

    snprintf(name, sizeof name, "example-%s", app->name ? app->name : "swan");
    int failed = golden(pixels, ui.width, ui.height, name, golden_dir, out_dir);
    if (!failed) {
        printf("%s: ok\n", name);
    }
    free(pixels);
    ui_free(&ui);
    return failed;
}
