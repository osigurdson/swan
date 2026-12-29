/* A link-only client for make check. */
#include "swan.h"

static void draw(sw_ui *ui, void *state) {
    (void)state;
    const float samples[] = { 0, 1, -1, 0 };
    swc_waveform(ui, samples, 4);
}

int main(void) {
    const sw_app app = { .name = "waveform", .draw = draw };
    return sw_run(&app);
}
