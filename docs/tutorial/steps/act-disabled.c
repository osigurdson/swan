/* 240x80@volume=100 */
struct counter *c = data;

sw_progress(ui, c->volume, sw_s.w_full);
if (sw_btn(ui, "Louder",
           sw_s.disabled(c->volume >= 100)))
    c->volume += 10;
