/* 240x104@size=1 */
struct counter *c = data;

sw_radio(ui, "Small", &c->size, 0);
sw_radio(ui, "Large", &c->size, 1);
sw_label(ui, c->size == 1 ? "$5" : "$3");
