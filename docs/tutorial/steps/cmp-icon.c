/* 240x40 */
sw_div(ui, sw_s.flex_row, sw_s.gap(4)) {
    swc_icon(ui, swc_icon_wifi);
    swc_icon(ui, swc_icon_cloud, sw_s.text.info);
    swc_icon(ui, swc_icon_heart, sw_s.text.error);
}
