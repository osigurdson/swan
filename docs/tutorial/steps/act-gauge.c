/* 240x80 */
static void gauge(sw_ui *ui, float full) {
    sw_rect r = sw_space(ui, 64, 64);

    sw_arc(ui, r, 6, 0, 1, sw_c.base_300);
    sw_arc(ui, r, 6, 0, full, sw_c.accent);
    sw_line(ui, 22, 33, 29, 40, 4, sw_c.accent);
    sw_line(ui, 29, 40, 43, 25, 4, sw_c.accent);
}

static void draw(sw_ui *ui, void *data) {
    struct counter *c = data;
    gauge(ui, c->volume / 100.0f);
}
