/* 240x88 */
static void tally(sw_ui *ui) {
    sw_div(ui) {
        int *count = sw_remember(ui, int);
        char text[32];

        snprintf(text, sizeof text,
                 "Clicked %d", *count);
        if (sw_btn(ui, text))
            *count += 1;
    }
}

static void draw(sw_ui *ui, void *data) {
    tally(ui);
    tally(ui);
}
