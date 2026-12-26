/* 240x160:nord */
sw_div(ui, sw_s.flex_1, sw_s.overflow_y_auto) {
    for (int i = 0; sw_theme_at(i); i++) {
        const char *name = sw_theme_at(i);
        bool on = !strcmp(name, sw_theme_name(ui));
        if (sw_btn(ui, name,
                   on ? sw_s.primary : sw_s.ghost))
            sw_set_theme(ui, name);
    }
}
