/* 240x80@open=1 240x48 */
struct counter *c = data;

if (swc_collapse(ui, "Advanced", &c->open))
    sw_range(ui, &c->volume, sw_s.w_full);
