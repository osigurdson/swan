/* 240x80@tab=1 */
static const char *const names[] = { "Day", "Week" };
struct counter *c = data;

swc_tabs(ui, names, 2, &c->tab);
if (c->tab == 0)
    sw_label(ui, "Sunny");
else
    sw_label(ui, "Rain from Tuesday");
