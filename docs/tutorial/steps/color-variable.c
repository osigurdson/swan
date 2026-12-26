/* 240x40 */
int used = 92;
sw_color color = used > 90 ? sw_c.error
                           : sw_c.success;

sw_label(ui, "Disk 92% full",
         sw_s.text_color(color));
