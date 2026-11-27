# AGENTS.md

swan is a small C11 library for Wayland panels. Its long-term goal is to replace the Waybar
clock pill. `README.md` covers usage. `swan-plan.md` holds the design, the current status and
the next steps, so start with its "Pick up here" section.

## Layout

- `include/swan.h`: the only public header. `struct swan_ui` is opaque.
- `src/`: the library (window, event loop, canvas, text). Builds into `.build/libswan.a`.
- `components/`: shipped components such as `swan_battery`. Compiled with only `include/` visible.
- `examples/`: a swan project of example UIs, one `.c` file each, built by the CLI against this
  checkout (`.swan-local` holds `..`). To add one, list it in `EXAMPLES` in the Makefile.
- `cli/`: the optional `swan` command (`init`, `run`, `build`, `link`). See `swan-cli-plan.md`.
- `tests/`: canvas and text tests, with golden images in `tests/golden/`.
- `fonts/`, `tools/embed-font.py`: the built-in font, compiled in as C data.

## Commands

```sh
make               # library and compile_commands.json
make test          # tests with ASan/UBSan and golden images
make check         # export check: only swan_* leave libswan.a
make format        # clang-format
make golden        # only after a deliberate visual change
make examples      # builds each example with cli/swan
cd examples && ../cli/swan run blink   # SWAN_DEBUG=1 logs each frame
```

Run `make test && make check && make examples` before you call a change done. The build uses `-Werror`.

## Rules

- **Keep the library and the app separate.** An app includes only `swan.h` and links
  `libswan.a`. Don't put app-specific sizes, colours or behaviour in `src/`. If an app needs
  something swan can't do, the fix is a new public `swan_*` call, or a note in the plan.
  Don't work around it with a special case.
- Internal functions are `static` or use the `swan__` prefix, and never appear in `swan.h`.
- `draw` only shows state. Reading the system belongs in `poll`.
- Keep release binaries small (about 75 KB, see `make examples-release`). Check the size of anything that adds weight.
- Update `swan-plan.md` when the status or a decision changes.
