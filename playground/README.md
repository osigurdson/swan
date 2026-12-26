# Swan playground

One offline page for trying Swan without a compiler: open `index.html`. It runs C as you type,
with a small interpreter and a JavaScript port of `src/layout.c` and `src/ui.c`.

Edit `src/` or `vendor/`, then run `python3 playground/build.py` to rebuild `index.html`.

- `src/api.js`: every style and call, with its help text. Completion, errors and the reference use it.
- `src/engine.js`: layout, widgets, input and painting.
- `src/interp.js`: the C interpreter.
- `src/app.js`: the page.

## Tests

Run these from the repository root. They write to `.build/playground/`.

```sh
mkdir -p .build/playground/parity
npm --prefix .build/playground install playwright-core

# The page itself. CHROMIUM is a Chromium or chrome-headless-shell binary.
CHROMIUM=/path/to/chrome-headless-shell node playground/tests/browser.js

# Layout against native Swan: the examples and 40 random layouts, compiled with swan.h.
make BUILD=.build/playground/native .build/playground/native/libswan.a
python3 playground/tests/parity/gen.py
node playground/tests/parity/run.js
```

The parity run allows 0.01 px, since Swan uses 32-bit floats. To run it in parts side by side, pass
a part and the number of parts, such as `run.js 0 4`.
