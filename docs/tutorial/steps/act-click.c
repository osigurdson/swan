/* 240x80 240x80@clicks=1 */
struct counter *c = data;
char text[32];

snprintf(text, sizeof text,
         "Clicks: %d", c->clicks);
sw_label(ui, text);
if (sw_btn(ui, "Add one"))
    c->clicks++;
