/* 240x80 240x80@volume=50 */
struct counter *c = data;

sw_progress(ui, c->volume, sw_s.w_full);
if (sw_btn(ui, "Louder"))
    c->volume += 10;
