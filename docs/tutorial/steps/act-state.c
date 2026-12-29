/* 240x112@click=120x56 */
static void place(sw_ui *ui, const char *name) {
    bool *open = sw_state(ui, bool);

    if (sw_btn(ui, name))
        *open = !*open;
    if (*open)
        sw_label(ui, "It is in Alberta.");
}

static void draw(sw_ui *ui, void *data) {
    place(ui, "Banff");
    place(ui, "Jasper");
}
