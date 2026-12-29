/* 240x48 */
static bool bars(sw_ui *ui, int *value) {
    int old = *value;
    sw_pointer p;
    sw_rect r = sw_space(ui, 220, 24,
                         sw_s.pointer(&p));

    if (p.down)
        *value = p.x * 100 / r.w;
    if (*value < 0)
        *value = 0;
    if (*value > 100)
        *value = 100;

    for (int i = 0; i < 10; i++) {
        sw_rect bar = { i * 22, 0, 18, r.h };
        sw_fill(ui, bar, 4, *value > i * 10
                ? sw_c.primary : sw_c.base_300);
    }
    return *value != old;
}
