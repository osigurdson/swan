# swan apps

<!-- folder -->
Each `NAME.c` here is a Wayland app built with swan, a small C11 library. Read `swan.h` first
(`swan path` prints its folder).

## Build

- Before finishing, run `swan shot NAME` and inspect `NAME.png` for clipping and alignment.
- `swan build` builds every app with warnings shown. Fix them all.
- `swan run NAME` runs a debug build with sanitizers. It opens a window and blocks, so leave
  running to the user.
- More files in one app: `swan run NAME more.c`. A library: `/* swan-pkg: libname */` in the
  source.
- For a desktop icon, make `NAME.svg` next to `NAME.c` to suit the app: a square viewBox, simple
  filled shapes, no text, images or filters. `swan install add NAME` uses it in the app menu, else
  swan's origami swan. The app doesn't draw it.
<!-- project -->
A Wayland app built with swan, a small C11 library. Read `swan.h` first. `swan.c` is generated: don't edit it.

## Build

- After building, run `SWAN_SHOT=shot.png ./NAME` and inspect `shot.png` for clipping and alignment.
- `make` builds every app in `APPS`, with warnings shown. Fix them all.
- `make DEBUG=1` builds with sanitizers. Running `./NAME` opens a window and blocks, so leave
  running to the user.
- More files in one app: `NAME_SOURCES` in the Makefile. Libraries: `NAME_PKGS`.
<!-- end -->
- For Linux metrics, include `swan-system.h` and use the `swansys_` prefix for functions
  and structs. Readers are synchronous. Keep slow reads off the UI thread.
- To use POSIX functions (`clock_gettime`, `opendir`), put `#define _POSIX_C_SOURCE 200809L`
  before the includes.

## Rules

- `draw` only reads the state. Reading files, clocks and devices goes in `poll`. Both run on the
  UI thread, so neither may block.
- Leaving a `swan_row`, `swan_col` or `swan_key` block with `return`, `break` or `goto` skips its
  close: call `swan_row_end`, `swan_col_end` or `swan_key_end` first.
- In loops over items that can change, wrap each item in `swan_key(ui, item->id) { ... }`.
- W, H, P, PX, PY and GAP use Tailwind 4 units (4 logical px each). `SWAN_P(2)` adds 8 px.
  Append `_PX` for pixels, as in `SWAN_W_PX(70)`.
- Rows and columns start with an 8 px gap. The window has 8 px padding. Labels default to
  `SWAN_TEXT_SM` (14 px).
- Use theme colours (`SWAN_BG(SWAN_BASE_200)`), not RGB.
- For a scrolling list, use `swan_col(ui, SWAN_OVERFLOW_Y_AUTO, SWAN_FLEX_1)` inside a
  height-limited column or window. Keep headers and footers outside the list.
- Quit with `exit(0)`.
- The font has only ASCII and @GLYPHS@. Anything else, emoji and icons included, shows as a box.

## Not available

Images, other fonts, keyboard shortcuts outside `swan_input`, docking to a screen
edge, more than one window, and widgets not in `swan.h`. Tell the user rather than working
around them.
