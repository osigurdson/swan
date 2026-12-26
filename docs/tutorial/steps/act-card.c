/* 240x56 240x56@open=1 */
struct counter *c = data;
sw_pointer card;

sw_div(ui, sw_s.pointer(&card),
       sw_s.p(2), sw_s.rounded.lg,
       c->open ? sw_s.bg.primary
               : sw_s.bg.base_200) {
    sw_label(ui, "Click anywhere on me");
}
if (card.clicked)
    c->open = !c->open;
