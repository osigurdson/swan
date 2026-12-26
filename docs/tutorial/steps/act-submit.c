/* 240x80@name=Ada,clicks=1 */
struct counter *c = data;
char text[48];

sw_input(ui, c->name, sizeof c->name, sw_s.w_full);
if (sw_input_submitted(ui))
    c->clicks++;
snprintf(text, sizeof text, "Enter: %d", c->clicks);
sw_label(ui, text);
