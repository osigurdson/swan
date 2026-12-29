/* 240x128@picked=1 */
static const char *const towns[] =
    { "Banff", "Calgary", "Jasper" };
struct counter *c = data;

for (int i = 0; i < 3; i++)
    sw_key(ui, i)
        if (sw_btn(ui, towns[i]))
            c->picked = i;
sw_label(ui, towns[c->picked], sw_s.text.primary);
