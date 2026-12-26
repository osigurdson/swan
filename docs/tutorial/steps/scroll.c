/* 240x140 */
sw_label(ui, "Inbox", sw_s.font.bold);
sw_div(ui, sw_s.flex_1, sw_s.overflow_y_auto) {
    for (int i = 1; i <= 20; i++) {
        char text[32];
        snprintf(text, sizeof text, "Message %d", i);
        sw_label(ui, text);
    }
}
