/* 200x118 200x118:nord 200x118:gruvbox 200x118:rose-pine 200x118:synthwave 200x118:latte 200x118:flexoki-light */
sw_div(ui, sw_s.bg.base_200, sw_s.p(2),
       sw_s.rounded.lg) {
    sw_label(ui, "Backup", sw_s.font.bold);
    sw_label(ui, "Last run: today",
             sw_s.text.muted);
    sw_btn(ui, "Back up now", sw_s.primary);
}
