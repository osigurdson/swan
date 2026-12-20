# swan

Small Wayland panels in plain C. Early work: a regular window with
labels, buttons, text fields, rows, columns, and a `poll` function the app uses to read the system. Text uses
a built-in subset of JetBrains Mono Nerd Font (`fonts/`, SIL OFL).

Swan asks the compositor for window decorations. On GNOME and other desktops
that leave them to apps, Swan draws a title bar with minimize, maximize and
close buttons. Drag the title to move, double-click to maximize or restore,
and drag an edge to resize. Window sizes in app code exclude the title bar.

Swan renders entirely on the CPU into Wayland shared memory. It reuses buffers
and supports partial repaints to keep memory use low and frames fast.

`SWAN_DEBUG=1 swan run` logs each frame and what caused it.

Read the [Swan book](docs/book.pdf) for a walkthrough with working C examples.

## Install

```sh
curl -fsSL https://osigurdson.github.io/swan/install.sh | sh
```

This installs the `swan` command and the library into `~/.local` (or `/usr/local` as root),
from the [latest release](https://osigurdson.github.io/swan/). Run `swan doctor` to see what
apps need to build. To pin a version, set `SWAN_VERSION=0.1.0` before `sh`.

## Build and run

Needs `wayland-client`, `xkbcommon`, `wayland-protocols` and `wayland-scanner`.

```sh
make            # .build/libswan.a and compile_commands.json
make check      # exports match both headers, and apps leave out unused components
make dist       # this version as it's installed (sources, header, starter), in .build/dist/
make install    # the swan command and this version: ~/.local, or /usr/local as root
make package    # the release archive and SHA256SUMS in .build/release/
make test       # canvas and text tests, with sanitisers and golden images
make golden     # rewrite golden images after a deliberate visual change
make format     # clang-format, using mib's .clang-format
make examples   # learning examples with sanitizers (examples-release for optimised builds)
make showcase   # larger apps, skipping daw when libpulse-simple is unavailable
make gallery    # refresh the screenshots with swan shot and ImageMagick (needs libpulse-simple)
```

## Examples for learning

[Examples](examples/) are short, self-contained programs. Start with
[counter](examples/counter.c) for buttons and state, [departures](examples/departures.c)
for moving rows, or [swatches](examples/swatches.c) for themes, or [packing](examples/packing.c) for scrolling.

[![Departure board with a watched route](docs/gallery/departures.png)](examples/departures.c)
[![Theme picker](docs/gallery/swatches.png)](examples/swatches.c)

## Showcase

[Showcase apps](showcase/) combine features in larger projects. Try the
[system dashboard](showcase/dashboard.c), [Linux process monitor](showcase/processes.c),
or [four-track sequencer](showcase/daw.c).

[![Four-track sequencer and master waveform](docs/gallery/daw.png)](showcase/daw.c)

Both directories use this checkout through `.swan-local`. From the repository root:

```sh
(cd examples && ../cli/swan run counter --watch)
(cd examples && ../cli/swan run packing --watch)
(cd examples && ../cli/swan shot packing)
```

Hyprland tiles new windows. To see the window at its requested size, float it:

```
windowrule = float, class:^(counter)$
```

## Screenshots and window size

Run these in a Swan folder to check layout without a Wayland display.

```sh
swan shot monitor                         # writes monitor.png
SWAN_THEME=light SWAN_SHOT_SCALE=2 swan shot monitor -o light.png
SWAN_SHOT_POLLS=60 swan shot monitor      # collect more samples
```

For an executable built with Make or another build system, run
`SWAN_SHOT=shot.png ./myapp`. Swan runs the app's startup poll, renders the
content without a title bar, writes a PNG and exits. Polls run back to back,
so time-based data may barely change. Scale (1–8) and poll count (1–10000)
both default to 1. The output can be up to 16384 pixels per side.

Omit either `width` or `height` in `struct swan_app` to fit that dimension
to the initial content. For example, `.width = 320` gives a 320 px wide
panel as tall as its contents. During measurement, `swan_window_rect` reports
zero for each automatic dimension. Swan calls `draw` again with the final
size. It keeps that size when content changes, so give lists that start
empty enough room to grow. A tiling compositor can still choose the size.

## Layout units

Width, height, padding and gaps use Tailwind 4 spacing. Each unit is 4 logical pixels.
`SWAN_P(2)` adds 8 px on all sides and `SWAN_PX(1.5)` adds 6 px left and right.
For exact pixels append `_PX`, as in `SWAN_W_PX(70)`. Rows and columns default to
an 8 px gap. The window adds 8 px of padding. Drawing and window sizes stay in pixels.

Labels default to 14 px. Use `SWAN_TEXT_XS` for 12 px, `SWAN_TEXT_2XL` for 24 px
and `SWAN_FONT_BOLD` for bold text.
Named radii such as `SWAN_ROUNDED_LG` (8 px) work alongside `SWAN_ROUNDED(n)` in pixels.

## Scrolling lists

Keep a header and footer fixed by making only the middle column scroll.
Give the window a height so the list has a limit, or give the column a
height such as `SWAN_H(60)` for a 240 px viewport.

```c
swan_label(ui, "Packing list", SWAN_FONT_BOLD);
swan_col(ui, SWAN_FLEX_1, SWAN_OVERFLOW_Y_AUTO) {
    for (int i = 0; i < count; i++) {
        swan_key(ui, items[i].id) {
            if (swan_button(ui, items[i].name))
                items[i].packed = !items[i].packed;
        }
    }
}
swan_label(ui, "Weekend hike", SWAN_TEXT(SWAN_MUTED));
```

Scroll with the wheel or touchpad over the column. Drag the thumb, or click
above or below it to move by a page. The scrollbar appears only when needed.
Tab brings a focused input into view. The offset stays with the column and
clamps when the list shrinks. To start at the top after a filter changes,
wrap the column in `swan_key(ui, filter_version)` and increment the version
when changing the filter.

## Text input

Keep a writable UTF-8 string in your app state, such as `char query[80]`
initialised to `""`. Pass the capacity in bytes, including space for the NUL.

```c
if (swan_input(ui, s->query, sizeof s->query, SWAN_W_FULL)) {
    filter(s->query);
}
if (swan_input_submitted(ui)) {
    choose_first_match();
}
```

Use `SWAN_AUTOFOCUS` on a `swan_input` to start typing as soon as the window
opens. The first marked field gets focus once, as in [search](examples/search.c).
Click or Tab to focus a field. Shift+Tab goes back and Escape clears focus.
Use the arrows, Home and End with Shift to select, or drag across text.
Backspace and Delete remove text. Ctrl+A/C/X/V select all, copy, cut and paste.
Clipboard transfers handle up to 4096 bytes of plain text on Linux. Paste
takes as much of the first line as fits, stopping at a UTF-8 character boundary.
Editing works by code point. The built-in font covers a subset of Unicode.
There is no input method or compose-key support yet.

## Components

Swan ships `swan_battery`, `swan_graph` and `swan_waveform`. Each component lives
in `components/` and builds against `swan.h` alone. The release linker drops unused
components. `make check` verifies this with four small apps.

`swan_graph` draws bars for values from 0 to 100, oldest first. Add
`SWAN_DOTTED` for the same dot spacing as the waveform. Each column shows
the peak of its samples. Inactive dots use the theme's `SWAN_BASE_300`.

```c
swan_graph(ui, history, 60, SWAN_DOTTED, SWAN_W_FULL, SWAN_BG(SWAN_PRIMARY));
```

By default, `swan_waveform` draws a continuous trace from each column's minimum
to its maximum. Add `SWAN_DOTTED` for a Braille-like grid or `SWAN_FILLED` to
mirror each column's largest absolute sample around zero. The DAW combines both.

```c
swan_waveform(ui, samples, count, SWAN_DOTTED, SWAN_FILLED,
              SWAN_BG(SWAN_PRIMARY), SWAN_W_FULL, SWAN_H(17.5));
```

For a fixed size, claim space with `swan_space` and draw relative to it with
`swan_fill`, `swan_text` and `swan_clip_begin` / `swan_clip_end`. For example,
Blink now draws its own light in place of the removed `swan_box` call.

```c
swan_fill(ui, swan_space(ui, 32, 32), 0, swan_color(ui, SWAN_PRIMARY));
```

For a drawing that grows with the layout, use `swan_custom`. Here a horizontal
line spans the available width and stays one physical pixel thick at every scale.

```c
static void line(const struct swan_canvas *c, const void *data, size_t bytes)
{
    (void)data;
    (void)bytes;
    struct swan_rect r = { 0, c->height / 2, c->width, 1 };
    swan_canvas_fill(c, r, c->color);
}

static void divider(struct swan_ui *ui)
{
    struct swan_drawing drawing = { .width = 80, .height = 8, .paint = line };
    swan_custom(ui, &drawing, SWAN_W_FULL, SWAN_BG(SWAN_MUTED));
}
```

The drawing's natural size is in logical pixels. Swan copies `drawing.bytes` from
`drawing.data` during `draw`, so a local array is fine. After layout, the callback
gets the copy and the final size in physical pixels. Keep it free of side effects
because repainting can skip or repeat the callback. `components/graph.c` shows
how to pass samples and forward the caller's styles.

## Caching parts of a window

For a panel that redraws often, give a row or column a `uint32_t` version.
Increment it when the contents change. A nested region can update on its own.

```c
swan_col(ui, SWAN_CACHE(state->mixer_version), SWAN_BG(SWAN_BASE_200)) {
    swan_label(ui, "Mixer");
    swan_row(ui, SWAN_CACHE(state->meter_version)) {
        swan_progress(ui, state->level, SWAN_FLEX_1);
    }
}
```

A new meter version repaints the meter row. A new mixer version repaints both.
Use a version that describes the current content across frames, since each Wayland
buffer can hold a different previous version. A one-frame dirty flag can miss updates.
Keep the usual poll and input logic to request frames. Swan still runs `draw`, layout
and hit testing, and handles hover, press, layout, scale and theme changes.

Painting inside a cached container is clipped to its bounds. Leave room for text and
custom drawings. Uncached backgrounds that cover a region can cause it to repaint too.
Apps without `SWAN_CACHE` continue to repaint the whole window.

## Linux system readings

Include [swan-system.h](include/swan-system.h) when you need metrics.
System functions and structs use the `swansys_` prefix. Keep the
state in your app and read it in `poll`. The first CPU reading establishes a baseline.

```c
#include "swan-system.h"

struct readings {
    struct swansys_cpu cpu;
    struct swansys_memory memory;
};

static bool poll(void *data)
{
    struct readings *r = data;  /* initialized with { 0 } in main */
    bool cpu_ok = swansys_read_cpu(&r->cpu);
    bool memory_ok = swansys_read_memory(&r->memory);
    return memory_ok || (cpu_ok && r->cpu.ready);
}
```

Use `cpu.percent` when `cpu.ready` is true. [Monitor](examples/monitor.c)
shows CPU and memory together. Other readers cover individual logical CPUs,
swap, battery, uptime and load averages.

| Reader | Example target | Result |
|---|---|---|
| `swansys_read_network(&net, "eth0")` | Interface name | Received and transmitted bytes per second |
| `swansys_read_disk_io(&io, "nvme0n1")` | Block device name | Bytes read and written per second |
| `swansys_read_disk(&disk, "/")` | Path on a filesystem | Total, used and available bytes and usage percent |
| `swansys_read_temperature(&celsius, path)` | A millidegree sensor such as `/sys/class/hwmon/hwmon2/temp1_input` | Degrees Celsius as a float |

Choose names and sensor paths for your machine. Keep a zero-initialized
`struct swansys_network` per interface and `struct swansys_disk_io` per block device.
Check the return value and `.ready` before displaying rates. The readers use
elapsed time between samples and reset the baseline on a device change or counter reset.

All reads are synchronous. Swan runs the app's `poll` on the UI thread.
For potentially slow operations such as querying a remote mount, sample on
an app-owned worker and copy completed snapshots into the UI state in `poll`.

[Processes](showcase/processes.c) keeps a sortable `struct swansys_processes`.
Each scan samples CPU and resident memory (RSS). Proportional memory (PSS)
requires a separate, potentially expensive `swansys_read_pss` per row. The app
staggers those reads and calls `swansys_free_processes` on exit.

## Library and app

For a UI, include `swan.h`. Both headers use the same library. Each system
function has its own archive member in `libswan.a`, so linking one reader
pulls in only that reader.

`make dist` generates one `swan.c` containing the library, Wayland protocol code,
embedded font and licences. Keep both headers next to it. The CLI and the
Makefile from `swan init --project` discard unused functions automatically.
For a manual build use the same section and linker flags.

```sh
cc -std=c11 -O2 -ffunction-sections -fdata-sections $(pkg-config --cflags wayland-client xkbcommon) -c swan.c
cc -std=c11 -O2 -Wl,--gc-sections -o app main.c swan.o $(pkg-config --libs wayland-client xkbcommon) -lm
```

## The swan command

`cli/swan` builds and runs apps outside this repo without a Makefile. `make install`
installs it with this version of swan: as a normal user into `~/.local` (no sudo), as root
into `/usr/local`; packagers set `PREFIX` and `DESTDIR`. `make uninstall` removes them.

The library is installed as `swan.h`, `swan-system.h` and `swan.c`, in `~/.local/share/swan/<version>/`. The
swan command compiles `swan.c` the first time a project uses it, in about two seconds, into
`~/.cache/swan/`, so one install works on any architecture. Versions follow semver: `make install` replaces the
installed version in the same series (`0.1.x`) and clears its cache, and a new series
(`0.2.0`) is added next to the old one. A project's `.swan-version` accepts later versions in
its series; if none is installed, it builds with the newest installed version and a warning.

```sh
make install                             # in this repo: ~/.local/bin/swan and the library
swan init myapp                          # myapp/ with myapp.c, editor setup, an agent guide and a pinned version
cd myapp
swan run myapp --watch                   # rebuilds and restarts when myapp.c is saved
cp ../examples/battery.c .               # add another app by saving its .c file here
swan run battery
swan build                               # every UI, optimised, as ./myapp, ./battery (about 100 KB each)
swan install add myapp -o mybar          # into ~/.local/bin, with an app menu entry
swan install ls                          # the apps swan installed
swan doctor                              # what's missing, and the command to install it
swan init myapp --project                # a plain C project: main.c, headers, swan.c, a Makefile and git
```

`swan init` also writes `AGENTS.md`, a short guide for coding agents, unless the folder has
one already or `--no-agents` is given. It says how to build, the rules `swan.h` doesn't spell
out, the built-in font's characters and what swan can't do yet, and leaves the API to
`swan.h`. A `--project` gets a version that builds with make. Both come from
`cli/templates/AGENTS.md`; `make check` fails if they name anything missing from the public headers.

For work on Swan itself, `make install-cli` links `~/.local/bin/swan` to `cli/swan`
so edits to the script take effect immediately. The examples and showcase use
their existing `.swan-local` files to build against the checkout. With
`--watch`, saving a file in Swan's `src/`, `system/`, `components/` or `include/` rebuilds both the library and app.
