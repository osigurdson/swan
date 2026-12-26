/* 240x48@guests=2 */
struct counter *c = data;

sw_div(ui, sw_s.flex_row, sw_s.items.center) {
    sw_label(ui, "Guests", sw_s.flex_1);
    swc_stepper(ui, &c->guests, 1, 8, 1);
}
