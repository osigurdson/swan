/* 240x72@open=1 */
struct counter *c = data;

sw_checkbox(ui, "Show details", &c->open);
if (c->open)
    sw_label(ui, "Here they are.");
