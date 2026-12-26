/* 240x48 */
static void stepper(sw_ui *ui, int *value) {
    sw_div(ui, sw_s.flex_row, sw_s.items.center) {
        if (sw_btn(ui, "-", sw_s.sm,
                   sw_s.disabled(*value <= 0)))
            *value -= 10;
        sw_progress(ui, *value, sw_s.flex_1);
        if (sw_btn(ui, "+", sw_s.sm,
                   sw_s.disabled(*value >= 100)))
            *value += 10;
    }
}

static void draw(sw_ui *ui, void *data) {
    struct counter *c = data;
    stepper(ui, &c->volume);
}
