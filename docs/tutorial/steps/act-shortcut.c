/* 240x48@clicks=0 */
struct counter *c = data;

if (sw_shortcut(ui, "ctrl+r"))
    c->clicks = 0;
if (sw_btn(ui, "Add one"))
    c->clicks++;
