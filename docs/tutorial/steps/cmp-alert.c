/* 240x96@open=1 */
struct counter *c = data;

if (sw_btn(ui, "Save"))
    c->open = true;
if (c->open)
    swc_alert(ui, "Saved", sw_s.success);
