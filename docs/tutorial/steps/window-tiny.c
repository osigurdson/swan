/* 100x50 */
if (sw_tiny(ui)) {
    sw_div(ui, sw_s.h_full, sw_s.items.center,
           sw_s.justify.center) {
        sw_label(ui, "21°", sw_s.text.xl,
                 sw_s.font.bold);
    }
    return;
}
/* ...the normal layout goes here... */
