# Swan playground

One offline page for trying the proposed `sw_` API: open `index.html`. It runs C as you type,
with a small interpreter and a JavaScript port of `src/layout.c` and `src/ui.c`. The library
doesn't have this API yet.

Edit `src/` or `vendor/`, then run `python3 playground/build.py` to rebuild `index.html`.

- `src/api.js`: every style and call, with its help text. Completion, errors and the reference use it.
- `src/engine.js`: layout, widgets, input and painting. Grids exist only here so far.
- `src/interp.js`: the C interpreter.
- `src/app.js`: the page.

## Tests

Run these from the repository root. They write to `.build/playground/`.

```sh
mkdir -p .build/playground/parity
npm --prefix .build/playground install playwright-core

# The page itself. CHROMIUM is a Chromium or chrome-headless-shell binary.
CHROMIUM=/path/to/chrome-headless-shell node playground/tests/browser.js

# Layout against native Swan, through a shim that maps the new names to today's swan.h.
make BUILD=.build/playground/native .build/playground/native/libswan.a
python3 playground/tests/parity/gen.py
node playground/tests/parity/run.js
```

One box in the parity run differs by 0.000001 px: Swan uses 32-bit floats.
