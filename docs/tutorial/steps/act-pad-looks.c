/* 240x176 +act-pad-styled */
static void draw(sw_ui *ui, void *data) {
    struct counter *c = data;

    pad(ui, &c->x, &c->y);
    pad(ui, &c->x, &c->y, sw_s.w_full, sw_s.h(14),
        sw_s.bg.accent, sw_s.rounded._3xl);
}
