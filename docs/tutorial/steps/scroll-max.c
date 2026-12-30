/* 240x140 */
sw_div(ui, sw_s.bg.primary,
       sw_s.text.base_content, sw_s.p(2),
       sw_s.max_h(18), sw_s.overflow_y_auto) {
    for (int i = 1; i <= 20; i++) {
        char text[32];
        snprintf(text, sizeof text, "Message %d", i);
        sw_label(ui, text);
    }
}
