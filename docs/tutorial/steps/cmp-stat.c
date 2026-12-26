/* 240x80@volume=64 */
struct counter *c = data;

sw_div(ui, sw_s.flex_row, sw_s.gap(4)) {
    swc_radial_progress(ui, c->volume);
    swc_stat(ui, "Downloads", "31K", "This month");
}
