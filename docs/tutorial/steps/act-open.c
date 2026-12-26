/* 240x80 240x80@open=1 */
struct counter *c = data;

if (sw_btn(ui, c->open ? "Hide" : "Show more"))
    c->open = !c->open;
if (c->open)
    sw_label(ui, "Here is some more.");
