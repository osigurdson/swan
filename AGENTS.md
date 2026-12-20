# AGENTS.md

swan is a small C11 library for Wayland panels. `README.md` covers usage and the swan command.

## Layout

- `include/`: the public API. `swan.h` (UI, `struct swan_ui` is opaque) and `swan-system.h`.
- `src/`: the library, built into `.build/libswan.a`. `swan.c` is the window, input and poll loop;
  `ui.c` builds the frame tree, `layout.c` does flex layout over a flat node array (no drawing),
  `themes.c` holds the themes, `canvas.c` and `tiny-font.c` draw pixels and glyphs, `shot.c`
  makes headless PNGs.
- `system/`: optional Linux metrics under `swansys_*`. One public function per source file, so
  archive users only link the readers they call.
- `components/`: shipped components such as `swan_battery`. Built with only `include/` visible,
  like an app.
- `examples/`: a swan project of teaching UIs, one `.c` file each, built by the CLI against this
  checkout (`.swan-local` points at `..`). List them in `EXAMPLES` in the Makefile. Only
  `CLI_EXAMPLES` ship with the CLI.
- `showcase/`: larger standalone apps, listed in `SHOWCASE`.
- `cli/`: the `swan` command, and `cli/templates/`. `cli/templates/AGENTS.md` is the guide that
  `swan init` gives app folders. Keep it to what `swan.h` doesn't say. `tools/agents-guide.py`
  generates the folder and `--project` versions.
- `tests/`: text, canvas and UI tests, plus `shot-test.c`, `system-test.c` and the CLI shell
  tests. Golden images are in `tests/golden/`.
- `tools/amalgamate.py`: joins the library into one `swan.c` for `make dist`, as SQLite does.
  It relies on clang-format's layout: file-scope declarations start in column 0.
- `fonts/`, `tools/embed-font.py`: the built-in font, compiled in as C data.

## Commands

```sh
make               # library and compile_commands.json
make test          # all tests, with ASan/UBSan and golden images
make check         # exports match the public headers; swan.c builds with -Werror
make examples      # builds each example with cli/swan
make showcase      # builds the showcase apps, skipping daw without libpulse-simple
make format        # clang-format (make format-check only reports)
make golden        # rewrite golden images, only after a deliberate visual change
cd examples && ../cli/swan shot blink  # writes blink.png without Wayland
cd examples && ../cli/swan run blink   # SWAN_DEBUG=1 logs each frame
```

Before calling a change done, run `make test && make check && make examples`. The build uses `-Werror`.

## Rules

- **Layout is Tailwind-flavoured, colour is DaisyUI-flavoured.** Containers are blocks:
  `swan_row(ui, ...) { }` and `swan_col(ui, ...) { }`, with optional `SWAN_*` styles. Before
  leaving a block early with `return`, `break` or `goto`, call `swan_row_end` or `swan_col_end`,
  or the close is skipped. W, H, P, PX, PY and GAP use Tailwind 4 units (4 logical px each);
  append `_PX` for pixels. Containers default to an 8 px gap and items stretch, as with
  `items-stretch`. Add `SWAN_ITEMS_CENTER` to rows that mix labels, buttons and icons.
  Colours are theme roles (`SWAN_BG(SWAN_PRIMARY)`), never hex. Text picks the `_CONTENT`
  colour of the background it sits on.
- Add to the core vocabulary only when an app needs it and can't be written well without it.
- **Keep the library and the apps separate.** Apps include `swan.h` (and optionally
  `swan-system.h`) and link `libswan.a`. Don't put app-specific sizes, colours or behaviour in
  `src/`. If an app needs something swan can't do, add a public `swan_*` call. Don't work around
  it with a special case.
- Internal functions are `static` or use the `swan__` prefix, and never appear in `swan.h`.
- `draw` only shows state. Reading the system belongs in `poll`.
- Keep release binaries small. Check the size of anything that adds weight; the README gives the
  expected size of an optimised example.

## Git workflow
- Commit small changes directly to main. Create branches for larger work when 
instructed. This is a small, single developer project in the early stages.
- Never re-write the history of main
- Never push, allow the user to do that.
