# Swan

Build native Wayland desktop applications in plain C.

[![Theme studio cycling through the built-in themes](docs/gallery/swatches.gif)](examples/swatches.c)

# Why Swan?
- Simple - Define your app directly in C
- Lightweight - Apps are tiny and self-contained
- Fast compilation - Iterate quickly
- Built-in layout and themeing

# A taste of Swan
```c
sw_div(ui, sw_s.flex_row, sw_s.items.center) {
    if (sw_btn(ui, "Up")) {
        state->count++;
    }

    if (sw_btn(ui, "Down")) {
        state->count--;
    }
}
```

Swan ships with a CLI app that makes development simple.
```sh
# Create a project
swan init myapp
cd myapp
# Develop your app - updates live
swan run myapp.c --watch 
# Build your app (optimized - usually a few hundred KiB at most)
swan build myapp.c
# Install / re-install your app (shows up in your system launcher)
swan install add myapp
# Remove your app
swan install rm myapp
```

Read the [Swan book](docs/book.pdf) to learn it, from a first window to caching and
system readings.

## Install

```sh
curl -fsSL https://osigurdson.github.io/swan/install.sh | sh
```

This installs the `swan` command and the library into `~/.local` (or `/usr/local` as root),
from the [latest release](https://osigurdson.github.io/swan/). Run `swan doctor` to see what
apps need to build. To pin a version, set `SWAN_VERSION=0.1.0` before `sh`.


## Quick start

```sh
swan init myapp           # myapp/ with myapp.c, editor setup and an agent guide
cd myapp
swan run myapp --watch    # rebuilds and restarts when myapp.c is saved
swan build                # every UI, optimised, about 220 KB each
```

## The `swan` command

```sh
swan init myapp --project                # a plain C project: main.c, headers, swan.c, Makefile
swan run myapp                           # build and run
swan install add myapp -o mybar          # into ~/.local/bin, with an app menu entry
swan install ls                          # the apps swan installed
swan doctor                              # what's missing, and the command to install it
SWAN_DEBUG=1 swan run myapp              # log each frame and what caused it
```

`swan init` also writes `AGENTS.md`, a short guide for coding agents, unless the folder has
one already or `--no-agents` is given.

Versions are `MAJOR.MINOR.PATCH`. `make install` replaces the installed version in the same
`MAJOR.MINOR` series (`0.1.2` replaces `0.1.1`), and a new series (`0.2.0`) sits beside it. A project's `.swan-version` accepts
later versions in its series.

## Examples and showcase

[Examples](examples/) are short, self-contained programs. Start with
[counter](examples/counter.c) for buttons and state, or see [search](examples/search.c)
for text input, [packing](examples/packing.c) for scrolling and [swatches](examples/swatches.c)
for themes.

[Showcase apps](showcase/) combine features in larger projects: a
[system dashboard](showcase/dashboard.c), a [Linux process monitor](showcase/processes.c),
a [code editor](showcase/editor.c) and a [four-track sequencer](showcase/daw.c).
GPU ones include a [scrolling shader gallery](showcase/shaders.c), a
[Mandelbrot explorer](showcase/fractal.c), [particles](showcase/sparks.c),
[the swan itself](showcase/swan.c), folded from glass,
[a system monitor made of it](showcase/swan-monitor.c), and [Nebula](showcase/nebula.c), where every
process is a glowing orb.

[![Process monitor with CPU, memory and a sortable table](docs/gallery/processes.png)](showcase/processes.c)

[![Four-track sequencer playing a song](docs/gallery/daw.gif)](showcase/daw.c)

Both directories build against this checkout through `.swan-local`:

```sh
(cd examples && ../cli/swan run counter --watch)
```

## Building Swan

Needs `wayland-client`, `xkbcommon`, `wayland-protocols` and `wayland-scanner`.

```sh
make            # .build/libswan.a and compile_commands.json
make test       # canvas and text tests, with sanitisers and golden images
make check      # exports match the headers, and apps leave out unused components
make examples   # learning examples with sanitizers (examples-release for optimised builds)
make showcase   # larger apps, skipping those whose tools or libraries are missing
make test-shaders test-presentation  # shaders (needs slangc, Vulkan, ImageMagick; the second also Sway and grim)
make dist       # sources, header and starter for this version, in .build/dist/
make package    # the release archive and SHA256SUMS in .build/release/
make install    # the swan command and this version: ~/.local, or /usr/local as root
make golden     # rewrite golden images after a deliberate visual change
make format     # clang-format, using mib's .clang-format
make gallery    # refresh the screenshots with swan shot (needs libpulse-simple and ImageMagick)
```

`make install` copies everything, so run it again after changing `cli/swan`, or use
`cli/swan` directly. With `--watch`, saving a file in `src/`, `system/`, `components/` or
`include/` rebuilds both the library and the app.

## Licences

Swan is [MIT licensed](LICENSE). Every app also contains third-party work: the
[font](fonts/OFL.txt) and its [icons](fonts/NERD-FONTS-LICENSE.txt), the
[theme colours](third_party/themes/THEMES-LICENSES.txt), and Wayland protocol code. Apps that use
`swan-icons.h` contain [Lucide icons](third_party/lucide/LICENSE). If you give your app to
other people, include their notices. The comment at the top of `swan.c` has the first three,
`swan-icons.h` has the icons' own, and each protocol's notice is above its code in the same
file, so shipping a copy of `swan.c` with the app covers all of them.
