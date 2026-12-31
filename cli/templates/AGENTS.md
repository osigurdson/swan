# swan apps

<!-- folder -->
Each `NAME.c` here is a Wayland app built with swan, a small C11 library. Read `swan.h` first
(`swan path` prints its folder), and test with `swan agent`.

## Build

- Test with `swan agent`, which needs no window. `swan agent --help` and the help of each command say the rest:
  - `swan agent inspect NAME` lists every control and text that is shown, with its state.
  - `swan agent check NAME --type 2+2 --key enter --expect label:4` uses the app and fails if it doesn't show
    that, if something doesn't fit, or for a bug that the sanitizers find. Check each thing the app does.
  - `swan agent shot NAME` writes `NAME.png`. Look at it before finishing, for what only eyes can judge.
  - All take `--size 400x300`. Try the sizes that the app has to support.
- To start from something close, run `swan init --example NAME`: `form` has fields and errors, `list` adds,
  removes and filters, `search` filters as you type, and `dashboard` and `monitor` show live data.
- `swan build` builds every app with warnings shown. Fix them all.
- `swan run NAME` runs a debug build with sanitizers. It opens a window and blocks, so leave
  running to the user. `--watch` leaves the sanitizers out, unless you add `--sanitize`.
- More files in one app: `swan run NAME more.c`. A library: `/* swan-pkg: libname */` in the
  source.
- For a desktop icon, make `NAME.svg` next to `NAME.c` to suit the app: a square viewBox, simple
  filled shapes, no text, images or filters. `swan install add NAME` uses it in the app menu, else
  swan's origami swan. The app doesn't draw it.
<!-- project -->
A Wayland app built with swan, a small C11 library. Read `swan.h` first. `swan.c` is generated: don't edit it.

## Build

- After `make DEBUG=1`, run `SWAN_SHOT=shot.png ./NAME` and inspect `shot.png` for clipping and
  alignment. Fix what it warns about; a plain `make` leaves the warnings and input out. `SWAN_SHOT_SIZE=400x300` shows another size, and `SWAN_SHOT_INPUT` has
  lines of input to do first, such as `type 2+2`, `key enter` and `click OK`.
- `make` builds every app in `APPS`, with warnings shown. Fix them all.
- `make DEBUG=1` builds with sanitizers. Running `./NAME` opens a window and blocks, so leave
  running to the user.
- More files in one app: `NAME_SOURCES` in the Makefile. Libraries: `NAME_PKGS`.
<!-- end -->
- If `clang-format` is installed, run `clang-format -i` on the `.c` files you change. Around a shader
  with a function that is one statement, put `// clang-format off` and `// clang-format on`.
- For Linux metrics, include `swan-system.h` and use the `sw_sys_` prefix for functions
  and structs. Readers are synchronous. Keep slow ones off the UI thread. Only the volume tells
  you when it changes, through a descriptor for `sw_io_read`.
- A bar at an edge of the screen, or something small in a corner, calls `sw_dock` in `start`. Keep what
  is under the mouse or open in `sw_state`, not in the app's state.
- Bars get the workspaces and the active window's title from `swan.h`, on any compositor that has
  the protocols. Don't talk to Hyprland's or Sway's own socket for them, nor run `wl-copy`: use
  `sw_copy`.
- To use POSIX functions (`clock_gettime`, `opendir`), put `#define _POSIX_C_SOURCE 200809L`
  before the includes.

## Rules

- `draw` only reads the state. Reading files, clocks and devices goes in callbacks that `start` sets
  up: `sw_io_every` for clocks, `/proc` and `/sys`, `sw_io_watch` for files that change,
  `sw_io_watch_devices` for chargers, USB and other hardware, and `sw_io_read` for pipes, sockets and slow
  files. Moving things goes in `step`; a shader that uses `f.time` moves by itself. All run on the
  UI thread, so none may block.
- Leaving a `sw_div`, `sw_key` or `sw_clip` block with `return`, `break` or `goto` skips its
  close: call `sw_div_end`, `sw_key_end` or `sw_clip_end` first.
- For what one part of the UI needs, such as whether it is open, use `bool *open = sw_state(ui, bool);`,
  like `useState` in React. It starts as 0 and is forgotten when that part isn't drawn. What the app
  would save, or show in two places, goes in the app's own struct.
- Work that takes longer than a frame goes in a `sw_task(ui, struct load)`, whose struct holds everything
  about it: starting values, buffers and results. `draw` reads it as `task->state`. For waiting, use
  `sw_task_run` and callbacks: `sw_io_stream` and `sw_io_write` for files and pipes, until `sw_task_done` or `sw_task_fail`. If
  nothing is left to wait for before that, the task fails. For more than about 100 ms of CPU, or a library
  call that blocks, use `sw_task_run_thread`: its function gets a copy of the struct, so put values in it and
  not pointers, call `sw_thread_show` for progress, and return if `sw_thread_cancelled`. Add `.max_fps = 5` to
  `sw_task` if numbers change too fast to read. For a search as you type, add `sw_s.debounce(300)` to the
  `sw_input`.
- Only make a thread yourself for something with a clock of its own, such as audio. Talk to it through `sw_channel`s,
  one for each direction, and receive with `sw_io_drain`, or `sw_io_listen` if the sender may make system calls.
- In loops over items that can change, wrap each item in `sw_key(ui, item->id) { ... }`. Without it
  they go by order, and one item gets another's `sw_state`. A `sw_div` for each doesn't help.
- Styles are Tailwind's names as members of `sw_s`: `flex-row` is `sw_s.flex_row`, `p-2` is
  `sw_s.p(2)`, `font-bold` is `sw_s.font.bold`. `flex` is never written: a `sw_div` is one already,
  and it stacks its children.
- w, h, min_w, max_h and so on, p, px, py and gap use Tailwind 4 units (4 logical px each). `sw_s.p(2)` adds 8 px.
  Append `_px` for pixels, as in `sw_s.w_px(70)`.
- Set `.max_width` and `.max_height` in `sw_app` if the app looks odd when it is stretched: a tiling
  compositor can make any window as large as the screen. The app is then in the middle of its tile.
- Unlike Tailwind, a div starts with an 8 px gap. The window has 8 px padding, which
  `.style = sw_s.p(0)` in `sw_app` removes. Labels default to `sw_s.text.sm` (14 px).
- Use theme colours (`sw_s.bg.base_200`, `sw_s.text.muted`), not raw ones. `sw_s.primary` and
  `sw_s.error` are for buttons only, like `btn-primary`.
- `sw_s.sm` and `sw_s.lg` are control sizes. For text, use `sw_s.text.lg`.
- To colour a div under the mouse, use `sw_s.hover.bg.base_300`, not a stored `sw_pointer`.
- Labels wrap, as in a browser. For one line, such as a name in a table row, add
  `sw_s.truncate` to the `sw_label`. It needs no `min-w-0`, and works on labels only. For a
  short value that must stay whole, such as "2 GB", use `sw_s.whitespace_nowrap`.
- For a scrolling list, use `sw_div(ui, sw_s.overflow_y_auto, sw_s.flex_1)` inside a
  height-limited div or window. Keep headers and footers outside the list.
- To put widgets over a shader, use `sw_s.absolute` and `sw_s.inset(0)`. If the shader moves, give
  their panel `sw_s.cache(version)`, or it is painted again for every frame.
- For a button that types into a `sw_input`, call `sw_input_insert(ui, text)` after the field. The
  field changes in the next frame, where `sw_input` returns true. Don't edit the buffer yourself.
- To remember a setting, call `sw_io_keep_int` or one of its siblings in `start`, on a field that holds
  the default. Don't write files for this. Never give a saved name another meaning: use a new name.
- Quit with `exit(0)`.
- The font has ASCII, the letters of European languages (Latin, Greek and Cyrillic) and of
  Vietnamese, and @GLYPHS@. Anything else, emoji included, shows as a box.
- For icons, include `swan-icons.h`, which has all of Lucide: `sw_icon(ui, sw_icon_wifi)`, or
  `sw_s.icon(sw_icon_save)` on a button, with `sw_s.title("Save")` to say what it does. Names are Lucide's with `_` for `-`; there are no brand logos.
- For a picture, `sw_img(ui, "cover.jpg", sw_s.w(40))` reads a PNG, JPEG or SVG file, found from
  where the app runs. For one that belongs to the app, write `SW_IMAGE(logo, "logo.png");` at the top of the
  file and `sw_img(ui, logo)`: it is then in the executable. Of an SVG, text,
  `<use>`, clipping, masks, filters and `<style>` aren't drawn, and stderr names what a file has of
  those: make paths of them. Other formats aren't supported.

## Not available

GIF, WebP and animated pictures, other fonts, more than one window, and widgets not in `swan.h`. Tell the user
rather than working around them.
