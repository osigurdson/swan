/* 240x80@click=60x20 240x48 */
struct counter *c = data;
bool *open = sw_state(ui, bool);

if (swc_collapse(ui, "Advanced", open))
    sw_range(ui, &c->volume, sw_s.w_full);
