/* */
static float unit(float n) {
    return n < 0 ? 0 : n > 1 ? 1 : n;
}

static void pad(sw_ui *ui, float *x, float *y, sw_style style) {
    sw_pointer p;
    sw_rect r = sw_space(ui, 220, 96,
                         sw_s.pointer(&p),
                         sw_s.bg.base_300,
                         sw_s.rounded.lg, style);
    int across = r.w - 16, down = r.h - 16;

    if (p.down) {
        *x = unit((p.x - 8) / across);
        *y = 1 - unit((p.y - 8) / down);
    }
    sw_rect dot = { *x * across, (1 - *y) * down,
                    16, 16 };
    sw_fill(ui, dot, 8, sw_c.secondary);
}
#define pad(ui, x, y, ...) \
    pad(ui, x, y, SW_STYLE(__VA_ARGS__))
