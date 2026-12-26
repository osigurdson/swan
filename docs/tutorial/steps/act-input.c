/* 240x80@name=Ada */
struct counter *c = data;
char text[48];

sw_input(ui, c->name, sizeof c->name, sw_s.w_full);
snprintf(text, sizeof text, "Hello, %s", c->name);
sw_label(ui, text);
