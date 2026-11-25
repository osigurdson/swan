# swan

Small Wayland panels in plain C. Early work (see `swan-plan.md`): a regular window with
labels, boxes, buttons, rows, and a `poll` function the app uses to read the system. Text uses
a built-in subset of JetBrains Mono Nerd Font (`fonts/`, SIL OFL).

`SWAN_DEBUG=1 ./blink` logs each frame and what caused it.

## Build and run

Needs `wayland-client`, `wayland-protocols` and `wayland-scanner`.

```sh
make            # .build/libswan.a and ./blink
./blink         # three blinking lights and a button that stops and starts them
./battery       # the shipped battery component and a custom clock pill
./cpu           # CPU usage at 10 Hz as a scrolling graph (a custom component)
make release    # optimised and stripped, in .build/release/ (about 75 KB each)
make check      # libswan.a exports exactly the functions swan.h declares
make test       # canvas and text tests, with sanitisers and golden images
make golden     # rewrite golden images after a deliberate visual change
make format     # clang-format, using mib's .clang-format
```

Hyprland tiles new windows. To see the window at its requested size, float it:

```
windowrule = float, class:^(blink)$
```

## Components

swan ships ready-made components (`ui_battery`), and the building blocks they are made from:
`ui_space`, `ui_fill`, `ui_clip_begin`/`ui_clip_end` and `ui_text`. `examples/battery.c` builds a
clock pill from them in app code. Shipped components live in `components/` and are compiled
with only `include/` visible, so they use nothing an app couldn't.

## Library and app

An app includes only `include/swan.h` and links `.build/libswan.a`. See `examples/blink.c`.
