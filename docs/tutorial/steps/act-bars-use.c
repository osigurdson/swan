/* 240x80@volume=80,clicks=3 +act-bars */
static void draw(sw_ui *ui, void *data) {
    struct counter *c = data;
    char text[32];

    if (bars(ui, &c->volume))
        c->clicks++;
    snprintf(text, sizeof text, "Changed %d times",
             c->clicks);
    sw_label(ui, text, sw_s.text.muted);
}
