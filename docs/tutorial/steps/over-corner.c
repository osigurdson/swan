/* 240x76 */
sw_div(ui, sw_s.p(3), sw_s.bg.base_200,
       sw_s.rounded.lg) {
    sw_label(ui, "Inbox", sw_s.font.bold);
    sw_label(ui, "Three new messages");
    swc_badge(ui, "3", sw_s.primary,
              sw_s.absolute, sw_s.top(2),
              sw_s.right(2));
}
