/* 240x160 */
sw_div(ui, sw_s.flex_1, sw_s.overflow_y_auto) {
    for (int i = 0; sw_theme_at(i); i++) {
        const char *name = sw_theme_at(i);
        if (sw_btn(ui, name))
            sw_set_theme(ui, name);
    }
}
