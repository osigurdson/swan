/* 240x72@volume=80 */
struct counter *c = data;
char text[32];

snprintf(text, sizeof text,
         "Volume: %d", c->volume);
sw_label(ui, text);
sw_range(ui, &c->volume, sw_s.w_full);
