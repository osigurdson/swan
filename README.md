# swan

Small Wayland panels in plain C. Early work (see `swan-plan.md`): a regular window with
labels, boxes, buttons, rows, and a `poll` function the app uses to read the system. Text uses
a built-in subset of JetBrains Mono Nerd Font (`fonts/`, SIL OFL).

`SWAN_DEBUG=1 swan run` logs each frame and what caused it.

## Build and run

Needs `wayland-client`, `wayland-protocols` and `wayland-scanner`.

```sh
make            # .build/libswan.a and compile_commands.json
make check      # exports match swan.h, and apps leave out unused components
make dist       # the library in the release layout, in .build/dist/
make test       # canvas and text tests, with sanitisers and golden images
make golden     # rewrite golden images after a deliberate visual change
make format     # clang-format, using mib's .clang-format
make examples   # build every example with the swan command (examples-release: optimised)
```

## Examples

`examples/` is a swan project like any other: a folder of UIs, one `.c` file each, built and
run with the swan command (below). Its `.swan-local` holds `..`, so it uses this checkout.

```sh
cd examples
swan run blink --watch   # three lights that blink, and a button
swan run battery         # the shipped battery component and a custom clock pill
swan run cpu             # CPU usage at 10 Hz as a scrolling graph
```

A new example: `swan new NAME` in `examples/`, then add `NAME` to `EXAMPLES` in the Makefile so
`make format` and the release layout include it. `swan new NAME --example cpu` copies one into a
project of your own.

Hyprland tiles new windows. To see the window at its requested size, float it:

```
windowrule = float, class:^(blink)$
```

## Components

swan ships ready-made components (`swan_battery`), and the building blocks they are made from:
`swan_space`, `swan_fill`, `swan_clip_begin`/`swan_clip_end` and `swan_text`. `examples/battery.c` builds a
clock pill from them in app code. Shipped components live in `components/` and are compiled
with only `include/` visible, so they use nothing an app couldn't.

## Library and app

An app includes only `include/swan.h` and links `libswan.a`, through `swan.pc` or the swan
command. See `examples/blink.c`.

## The swan command

`cli/swan` builds and runs apps outside this repo without a Makefile. It's optional: the
library is still plain C, and `swan.pc` works from any Makefile. For now it uses a local
checkout of swan; downloading releases comes later (see `swan-cli-plan.md`).

```sh
make install-cli                         # links ~/.local/bin/swan to cli/swan
swan init myuis --link ~/dev/scratch/swan   # a folder for UIs, with a starter bar.c
cd myuis
swan run bar --watch                     # rebuilds and restarts when bar.c is saved
swan new battery --example battery       # another UI in the same folder
swan run battery
swan build --release                     # every UI, as ./bar, ./battery (about 70 KB each)
swan install bar -o mybar                # into ~/.local/bin
swan doctor                              # what's missing, and the command to install it
```

`swan link` builds this checkout's `make dist` (the library in the release layout, in
`.build/dist/`) and builds apps against it, so edits to swan show up in linked apps. With
`--watch`, saving a file in swan's `src/`, `components/` or `include/` rebuilds both.
