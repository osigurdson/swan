/* 460x288:dracula 460x288:synthwave 460x288:latte 460x288:gruvbox */
sw_div(ui, sw_s.flex_row, sw_s.h(68)) {
    sw_div(ui, sw_s.w(40), sw_s.overflow_y_auto) {
        for (int i = 0; sw_theme_at(i); i++) {
            const char *name = sw_theme_at(i);
            bool on = !strcmp(name, sw_theme_name(ui));
            if (sw_btn(ui, name, on ? sw_s.primary : sw_s.ghost,
                       sw_s.scroll_into_view(on)))
                sw_set_theme(ui, name);
        }
    }
    sw_div(ui, sw_s.flex_1, sw_s.justify.center, sw_s.gap(4), sw_s.p(4),
           sw_s.bg.base_200, sw_s.rounded.lg) {
        sw_label(ui, sw_theme_name(ui), sw_s.text._2xl, sw_s.font.bold);
        sw_progress(ui, 90, sw_s.w_full);
        sw_progress(ui, 70, sw_s.w_full, sw_s.bg.secondary);
        sw_progress(ui, 50, sw_s.w_full, sw_s.bg.accent);
        sw_div(ui, sw_s.flex_row) {
            if (sw_btn(ui, "Prev", sw_s.flex_1, sw_s.secondary))
                sw_prev_theme(ui);
            if (sw_btn(ui, "Next", sw_s.flex_1, sw_s.primary))
                sw_next_theme(ui);
        }
    }
}
