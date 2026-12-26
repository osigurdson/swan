/* 240x56 */
const sw_style card =
    SW_STYLE(sw_s.flex_1, sw_s.p(2),
             sw_s.bg.base_200, sw_s.rounded.lg);

sw_div(ui, sw_s.flex_row) {
    sw_label(ui, "Inbox", card);
    sw_label(ui, "Today", card, sw_s.bg.primary);
}
