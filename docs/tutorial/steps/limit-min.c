/* 240x68 */
sw_style number_style = SW_STYLE(sw_s.min_w(10),
                                 sw_s.text.right);
sw_div(ui, sw_s.flex_row) {
    sw_label(ui, "7%", number_style);
    sw_label(ui, "Processor");
}
sw_div(ui, sw_s.flex_row) {
    sw_label(ui, "64%", number_style);
    sw_label(ui, "Memory");
}
