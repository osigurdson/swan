/* 240x148 */
const sw_style box =
    SW_STYLE(sw_s.p(1), sw_s.rounded.md);

sw_label(ui, "Update ready", box, sw_s.bg.info);
sw_label(ui, "Backup done", box, sw_s.bg.success);
sw_label(ui, "Battery low", box, sw_s.bg.warning);
sw_label(ui, "No network", box, sw_s.bg.error);
