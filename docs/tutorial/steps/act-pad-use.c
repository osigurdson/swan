/* 240x136@x=0.75,y=0.5 +act-pad */
static void draw(sw_ui *ui, void *data) {
    struct counter *c = data;
    char text[32];

    pad(ui, &c->x, &c->y);
    snprintf(text, sizeof text, "x %.2f   y %.2f",
             c->x, c->y);
    sw_label(ui, text);
}
