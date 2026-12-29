// The one page at the end of the book. make check compiles the blocks marked c; see
// tests/field-guide.py for the names that they can use.
#import "book-style.typ": ink

#let part(name, code) = block(breakable: false, above: 7pt, below: 0pt, width: 100%)[
  #block(below: 3pt, text(size: 8.5pt, weight: "bold", fill: rgb("#6A4FB0"), name))
  #code
]

#page(margin: (x: 30pt, top: 26pt, bottom: 24pt), header: none, footer: none)[
#show heading.where(level: 1): it => block(below: 7pt, text(size: 17pt, it.body))
#show raw.where(block: true): it => block(
  width: 100%, inset: (x: 5pt, y: 4.5pt), fill: rgb("#F5F6FB"), stroke: 0.4pt + rgb("#C4C5C9"),
  { set text(size: 6.5pt, fill: ink); set par(leading: 0.5em, justify: false); it.lines.join(linebreak()) },
)
= Field Guide <app:field-guide>
#columns(2, gutter: 11pt)[
#part[A whole app: `swan run hello`][
```c
#include "swan.h"

struct state { int clicks; };

static void draw(sw_ui *ui, void *data) {
    struct state *s = data;
    if (sw_btn(ui, "Click", sw_s.primary))
        s->clicks++;
}

int main(void) {
    struct state s = { 0 };
    sw_app app = { .state = &s, .draw = draw };
    return sw_run(&app);
}
```]
#part[More for `sw_app`][
```c
app.start = start;    // once, at the start
app.width = 320;      // the first size; else it fits
app.max_width = 640;  // never drawn larger
app.theme = "nord";   // else the desktop's theme
app.style = SW_STYLE(sw_s.p(4), sw_s.bg.base_200);
```]
#part[Layout: 1 is 4 px, and `_px` is pixels][
```c
sw_div(ui, sw_s.flex_row, sw_s.gap(2)) {   // or flex_col
    sw_div(ui, sw_s.flex_1) { }            // share
    sw_spacer(ui);                         // a gap
}
sw_div(ui, sw_s.grid_cols(3)) { }          // col_span(2)
sw_div(ui, sw_s.items.center, sw_s.justify.between) { }
sw_div(ui, sw_s.w(40), sw_s.h_px(90)) { }  // or w_full
sw_div(ui, sw_s.min_w(0), sw_s.max_w(80)) { }
sw_div(ui, sw_s.p(3), sw_s.px(4), sw_s.py(2)) { }
sw_div(ui, sw_s.flex_1, sw_s.overflow_y_auto) { }
sw_div(ui, sw_s.absolute, sw_s.top(2), sw_s.right(2)) { }
sw_div(ui, sw_md(ui) ? sw_s.flex_row : sw_s.flex_col) { }
sw_style card = SW_STYLE(sw_s.p(4), sw_s.rounded.lg);
sw_div(ui, card) { }  // sw_div_end(ui) before a return
```]
#part[Color and text][
```c
sw_div(ui, sw_s.bg.base_200, sw_s.hover.bg.base_300) { }
sw_label(ui, "Big", sw_s.text._2xl, sw_s.font.bold);
sw_label(ui, "Quiet", sw_s.text.muted, sw_s.text.sm);
sw_label(ui, "Right", sw_s.text.right, sw_s.w_full);
sw_label(ui, "One line...", sw_s.truncate);
sw_set_theme(ui, "gruvbox-light");
```
#v(3pt)
#set text(size: 7.4pt)
#set par(justify: false, leading: 0.45em)
*Roles:* `base_100`, `base_200`, `base_300`, `primary`, `secondary`, `accent`, `neutral`, `info`,
`success`, `warning`, `error`. Text on them picks a color that you can read.]
#part[Drawing][
```c
sw_rect r = sw_space(ui, 120, 40);
sw_fill(ui, r, 8, sw_c.base_300);  // 8 px round corners
sw_line(ui, 0, 0, 120, 40, 2, sw_c.primary);
sw_text(ui, 8, 8, "Hi", sw_c.base_content);
```]
#colbreak()
#part[Controls: true when someone used them][
```c
if (sw_btn(ui, "Save", sw_s.primary)) { }  // or ghost
if (sw_input(ui, text, sizeof text, sw_s.autofocus)) { }
if (sw_input_submitted(ui)) { }            // Enter
sw_textarea(ui, text, sizeof text, sw_s.h(40));
sw_checkbox(ui, "Start at login", &on);
sw_radio(ui, "Small", &size, 0);
sw_range(ui, &volume, sw_s.w_full);        // 0 to 100
sw_progress(ui, 40);
if (sw_shortcut(ui, "ctrl+s")) { }
sw_btn(ui, "Off", sw_s.disabled(!on), sw_s.title("Why"));
```]
#part[Components: only those you use are in your app][
```c
sw_toggle(ui, "Wi-Fi", &on);
sw_tabs(ui, names, 3, &tab);
if (sw_collapse(ui, "More", &on)) { }
sw_stepper(ui, &guests, 1, 8, 1);  // min, max, step
sw_pad(ui, &x, &y);
sw_icon(ui, sw_icon_wifi);         // swan-icons.h
sw_btn(ui, "", sw_s.icon(sw_icon_save));
sw_img(ui, "me.jpg", sw_s.w(20));  // SW_IMAGE puts it in the app
sw_badge(ui, "New", sw_s.success);
sw_alert(ui, "Saved", sw_s.success);
sw_divider(ui, "or");              // "" for only a line
sw_stat(ui, "Orders", "128", "12 today");
sw_radial_progress(ui, 70);
sw_graph(ui, values, 60);
sw_waveform(ui, values, 60);
```]
#part[State and lists][
```c
bool *open = sw_state(ui, bool);  // for this place
for (int i = 0; i < count; i++)
    sw_key(ui, items[i].id) {     // keeps a row's state
        sw_label(ui, items[i].name);
    }
```]
#part[In `start`: time, files and settings][
```c
sw_every(io, 1000, tick);          // each second
sw_watch(io, "/tmp/notes", tick);  // when it changes
sw_keep_int(io, "volume", &volume, 0, 100);
sw_keep_bool(io, "on", &on);       // saved between runs
sw_dock(io, SW_DOCK_TOP);          // a bar, not a window
```]
#part[Linux, from `swan-system.h`][
```c
sw_sys_read_cpu(&cpu);          // cpu.percent
sw_sys_read_memory(&memory);    // memory.percent
sw_sys_read_battery(&battery);  // battery.percent
```]
#part[The command][
```console
swan init myapps         swan run hello --watch
swan shot hello          swan build hello
swan install add hello   swan doctor
```]
]
]
