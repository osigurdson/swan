/* 240x40:light@open=1 */
struct counter *c = data;

if (swc_toggle(ui, "Light mode", &c->open))
    sw_set_theme(ui, c->open ? "light" : "dark");
