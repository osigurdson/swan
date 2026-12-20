# AGENTS.md

swan is a small C11 library for Wayland panels. Its long-term goal is to replace the Waybar
clock pill. `README.md` covers usage. `swan-plan.md` holds the design, the current status and
the next steps, so start with its "Pick up here" section.

## Layout

- `include/swan.h`: public UI API. `struct swan_ui` is opaque.
- `include/swan-system.h` and `system/` provide optional Linux metrics under `swansys_*`. Keep one public
  function per source file so archive users only link the readers they call.
- `src/`: the library. Builds into `.build/libswan.a`.
  - `swan.c`: the Wayland window, input and the poll loop.
  - `shot.c`: headless PNG screenshots.
  - `ui.c`: the frame. `draw` builds a tree of nodes, then it is laid out and painted.
  - `layout.c`: flex-style layout over a flat node array (no drawing, tested directly).
  - `themes.c`: the built-in themes. `canvas.c`, `tiny-font.c`: pixels and glyphs.
- `components/`: shipped components such as `swan_battery`. Compiled with only `include/` visible.
- `examples/`: a swan project of example UIs, one `.c` file each, built by the CLI against this
  checkout (`.swan-local` holds `..`). List teaching apps in `EXAMPLES` in the Makefile.
- `showcase/`: larger standalone apps. List them in `SHOWCASE`. Both folders have a README
  and ignore their binaries. Only `CLI_EXAMPLES` ship with the CLI.
- `cli/`: the optional `swan` command (`init`, `run`, `build`, `shot`). See `swan-cli-plan.md`.
- `tests/`: canvas and text tests, and `ui-test.c`, which checks layout numbers and renders
  whole apps headless. Golden images are in `tests/golden/`.
- `fonts/`, `tools/embed-font.py`: the built-in font, compiled in as C data.
- `cli/templates/AGENTS.md`: the guide `swan init` gives app folders, for agents writing swan
  apps. Keep it short: only what `swan.h` doesn't say. `tools/agents-guide.py` makes the folder
  and `--project` versions and fills in the font's characters.
- `tools/amalgamate.py`: joins the library into one `swan.c` for `make dist`, as SQLite does,
  making every global that outside `swan_*` and `swansys_*` static. It relies on clang-format's layout: file-scope
  declarations start in column 0.

## Commands

```sh
make               # library and compile_commands.json
make test          # tests with ASan/UBSan and golden images
make check         # only swan_* and swansys_* leave libswan.a and swan.c; swan.c builds with -Werror
make format        # clang-format
make golden        # only after a deliberate visual change
make examples      # builds each example with cli/swan
make showcase      # build larger apps, skipping daw without libpulse-simple
make gallery       # regenerate README screenshots with ImageMagick and swan shot
cd examples && ../cli/swan shot blink  # writes blink.png without Wayland
cd examples && ../cli/swan run blink   # SWAN_DEBUG=1 logs each frame
```

Run `make test && make check && make examples` before you call a change done. The build uses `-Werror`.

## Rules

- **Layout is Tailwind-flavoured, colour is DaisyUI-flavoured.** Containers are
  blocks, `swan_row(ui, ...) { }` and `swan_col(ui, ...) { }`, with optional `SWAN_*` styles.
  To leave a block early with `return`, `break` or `goto`, call `swan_row_end`/`swan_col_end`
  first; otherwise the close is skipped. W, H, P, PX, PY and GAP use Tailwind 4 units
  (4 logical px each). Append `_PX` for pixels. Containers have an 8 px gap by default, and items stretch across like Tailwind's
  `items-stretch`: add `SWAN_ITEMS_CENTER` to rows that mix labels, buttons and icons.
  Colours are theme roles (`SWAN_BG(SWAN_PRIMARY)`), not hex. Text picks the `_CONTENT`
  colour of the background it's on.
- Grow the core vocabulary only when an app needs it and can't be written well without it.

- **Keep the library and the app separate.** An app includes `swan.h`, optionally `swan-system.h`, and links
  `libswan.a`. Don't put app-specific sizes, colours or behaviour in `src/`. If an app needs
  something swan can't do, the fix is a new public `swan_*` call, or a note in the plan.
  Don't work around it with a special case.
- Internal functions are `static` or use the `swan__` prefix, and never appear in `swan.h`.
- `draw` only shows state. Reading the system belongs in `poll`.
- Keep release binaries small (about 75 KB, see `make examples-release`). Check the size of anything that adds weight.
- Update `swan-plan.md` when the status or a decision changes.
