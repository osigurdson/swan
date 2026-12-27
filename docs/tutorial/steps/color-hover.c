/* 240x100 240x100@mouse=60x62 */
const char *names[] = { "Inbox", "Sent" };
for (int i = 0; i < 2; i++) {
    sw_div(ui, sw_s.p(2), sw_s.rounded.md,
           sw_s.bg.base_200,
           sw_s.hover.bg.primary) {
        sw_label(ui, names[i]);
    }
}
