/* 320x100 680x60 */
sw_div(ui, sw_sm(ui) ? sw_s.flex_row
                     : sw_s.flex_col) {
    sw_label(ui, "Now: 21° and sunny", sw_s.p(2),
             sw_s.flex_1, sw_s.bg.base_200);
    sw_label(ui, "Tonight: 12° and clear", sw_s.p(2),
             sw_s.flex_1, sw_s.bg.base_200);
}
