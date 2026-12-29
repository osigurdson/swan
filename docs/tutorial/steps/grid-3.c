/* 240x92 */
const char *days[] = { "Mon", "Tue", "Wed",
                       "Thu", "Fri", "Sat" };

sw_div(ui, sw_s.grid_cols(3)) {
    for (int i = 0; i < 6; i++) {
        sw_label(ui, days[i], sw_s.p(2),
                 sw_s.bg.base_200);
    }
}
