/* 240x92 */
sw_div(ui, sw_s.grid_cols(3), sw_s.grow(1)) {
    sw_btn(ui, "1");
    sw_btn(ui, "2");
    sw_btn(ui, "=", sw_s.row_span(2));
    sw_btn(ui, "0", sw_s.col_span(2));
}
