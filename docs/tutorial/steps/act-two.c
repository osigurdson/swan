/* 240x136 +act-stepper */
static void draw(sw_ui *ui, void *data) {
    struct counter *c = data;
    sw_label(ui, "Volume");
    stepper(ui, &c->volume);
    sw_label(ui, "Bass");
    stepper(ui, &c->bass);
}
