/* 240x136 */
sw_div(ui, sw_s.flex_1, sw_s.p(3),
       sw_s.bg.primary, sw_s.rounded.lg) {
    sw_label(ui, "Now playing");
    sw_label(ui, "Swan Lake", sw_s.text._2xl);
    sw_div(ui, sw_s.absolute, sw_s.inset(0),
           sw_s.p(2)) {
        sw_spacer(ui);
        sw_div(ui, sw_s.p(2), sw_s.rounded.md,
               sw_s.bg.base_100,
               sw_s.bg_opacity(60)) {
            sw_label(ui, "Act 2, scene 10");
        }
    }
}
