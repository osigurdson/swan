# swan apps

<!-- folder -->
Each `NAME.c` here is a Wayland app built with swan, a small C11 library.

## Look things up

- Start with `swan agent docs`, which says how swan works and lists the topics. Then read those that the
  app needs, such as `swan agent docs layout styles controls`: a sentence on each call.
- Before you use a call for the first time, read all about it: `swan agent docs sw_input sw_s.debounce`.
- To find something, use other words: `swan agent docs save preferences`, or `swan agent docs icons battery wifi`.
- Don't read the headers whole. `swan.h` is long, and `swan-icons.h` is far longer.

## Build

- Test with `swan agent`, which needs no window. `swan agent --help` and the help of each command say the rest:
  - `swan agent inspect NAME` lists every control and text that is shown, with its state.
  - `swan agent check NAME --type 2+2 --key enter --expect label:4` uses the app and fails if it doesn't show
    that, if something doesn't fit, or for a bug that the sanitizers find. Check each thing the app does.
  - `swan agent shot NAME` writes `NAME.png`. Look at it before finishing, for what only eyes can judge.
  - `--wait 3` lets time pass for timers, and `--tasks hold` leaves tasks running, to check progress and Cancel.
  - `swan agent explore NAME` tries clicks, keys, timers and tasks in every order for 5 seconds, and finds
    crashes and broken rules. The rules are a function, `.rules` in `sw_app`, that says what is wrong with the
    state: write the two or three things that must always be true, no more. Use it where the order matters, such
    as with a timer, a task or a list. It isn't for what only shows data. `--skip TEXT` what would delete files or send
    something, as it really clicks.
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
A Wayland app built with swan, a small C11 library. `swan.c` is generated: don't read or edit it.

## Look things up

- The first 45 lines of `swan.h` say how swan works. It is long, so don't read the rest whole:
  `grep -n @defgroup *.h` lists its topics, and each goes on to its `@}`. Above each call is a comment on it.
- Don't read `swan-icons.h`, which is far longer. Find icons with
  `grep -oE 'sw_icon_[a-z0-9_]*wifi[a-z0-9_]*' swan-icons.h`.
- If the `swan` command is installed, `swan agent docs` does both, and searches.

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
- For Linux metrics, include `swan-system.h`. Its readers are synchronous, so keep slow ones off the UI thread.
- A bar at an edge of the screen, or something small in a corner, calls `sw_dock` in `start`. Bars get the
  workspaces and the active window's title from `swan.h`: don't talk to Hyprland's or Sway's own socket. Copy with
  `sw_copy`, not `wl-copy`.
- To time something, use `sw_now_ms`. For POSIX functions (`localtime_r`, `opendir`), put
  `#define _POSIX_C_SOURCE 200809L` before the includes.

## Rules

- `draw` only reads the state. Reading files, clocks and devices goes in callbacks that `start` sets
  up, such as `sw_io_every` for clocks, `/proc` and `/sys`, and `sw_io_watch` for files that change.
  Moving things goes in `step`. All run on the UI thread, so none may block.
- Leaving a `sw_div`, `sw_key` or `sw_clip` block with `return`, `break` or `goto` skips its
  close: call `sw_div_end`, `sw_key_end` or `sw_clip_end` first.
- In loops over items that can change, wrap each item in `sw_key(ui, item->id) { ... }`. Without it
  they go by order, and one item gets another's `sw_state`. A `sw_div` for each doesn't help.
- What one part of the UI needs, such as whether it is open, goes in `sw_state`. What the app
  would save, or show in two places, goes in the app's own struct.
- Work that takes longer than a frame goes in a `sw_task`. Only make a thread yourself for something with a
  clock of its own, such as audio, and talk to it through `sw_channel`s.
- To remember a setting, call `sw_io_keep_int` or one of its siblings in `start`. Don't write files for this.
- Styles are Tailwind's names as members of `sw_s`: `flex-row` is `sw_s.flex_row`, and `p-2` is
  `sw_s.p(2)`, which adds 8 px. Unlike Tailwind, a div stacks its children and starts with an 8 px gap.
- Use theme colours (`sw_s.bg.base_200`, `sw_s.text.muted`), not raw ones. `sw_s.primary` and
  `sw_s.error` are for buttons and other controls, like `btn-primary`.
- `sw_s.sm` and `sw_s.lg` are control sizes. For text, use `sw_s.text.lg`.
- Labels wrap, as in a browser. For one line, such as a name in a table row, add
  `sw_s.truncate` to the `sw_label`. For a short value that must stay whole, such as "2 GB", use
  `sw_s.whitespace_nowrap`.
- For a scrolling list, use `sw_div(ui, sw_s.overflow_y_auto, sw_s.flex_1)` inside a
  height-limited div or window. Keep headers and footers outside the list.
- A tiling compositor can make any window as large as the screen. If the app looks odd when it is stretched, set
  `.max_width` and `.max_height` in `sw_app`.
- Quit with `exit(0)`.
- The font has ASCII, the letters of European languages (Latin, Greek and Cyrillic) and of
  Vietnamese, and @GLYPHS@. Anything else, emoji included, shows as a box.
- For icons, include `swan-icons.h`: `sw_icon(ui, sw_icon_wifi)`, or `sw_s.icon(sw_icon_save)` on a button, with
  `sw_s.title("Save")` to say what it does. There are no brand logos.
- For pictures that belong to the app, use `SW_IMAGE`, which puts them in the executable.

## Not available

GIF, WebP and animated pictures, other fonts, more than one window, and widgets not in `swan.h`. Tell the user
rather than working around them.
