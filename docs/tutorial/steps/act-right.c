/* 240x56@clicks=2 */
struct counter *c = data;
sw_pointer count;
char text[32];

snprintf(text, sizeof text, "Clicks: %d", c->clicks);
sw_label(ui, text, sw_s.pointer(&count));
if (count.clicked)
    c->clicks++;
if (count.right_clicked)
    c->clicks = 0;
