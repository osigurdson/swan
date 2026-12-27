<h1 align="center">
  <img src="docs/figures/swan-logo.svg" width="120" alt=""><br>
  Swan
</h1>

<p align="center">
  <b>Small, efficient, native Linux apps in plain C, with Tailwind-like layout and built-in theming.</b>
</p>

<p align="center">
  <a href="examples/player.c"><img src="docs/gallery/player.png" width="776" alt="A music player's controls, in a dark blue theme and a light one"></a>
</p>

<p align="center"><i>Made with Swan: <a href="examples/player.c">one small C file</a> in two of the built-in themes, Catppuccin and Latte.</i></p>

## Learn it with the Swan book

You only need to know a little C, and it is easy to get started. Download the swan cli and build your first app in 30 seconds.

[![Four pages of the Swan book, with code beside the window it makes](docs/gallery/book.png)](docs/book.pdf)

**[Read the Swan book](docs/book.pdf)** (PDF). It starts with your first window and goes one
small step at a time, with a picture of what each step makes. It covers layout, themes,
controls, reading the system, drawing with shaders and installing your finished app.

## Why Swan?

- **Simple** - Define your app directly in C
- **Lightweight** - Apps are tiny and self-contained, for Wayland
- **Built-in layout and theming** - Tailwind-like layout, with 30 built-in themes
- **Shaders when you want them** - Draw with the GPU. Apps that don't use it need no GPU,
  drivers or the associated memory overhead
- **Get started quickly** - Download the `swan` command and have a working app in 30 seconds

## Install

```sh
curl -fsSL https://osigurdson.github.io/swan/install.sh | sh
```

Then make your first app:

```sh
swan doctor                  # checks that you have what apps need to build
swan init helloswan          # helloswan/ with helloswan.c and editor setup
cd helloswan
swan run helloswan --watch   # updates the window when you save helloswan.c
```

Most desktops need little or nothing more. If something is missing, `swan doctor` gives you the
command that installs it.

## The `swan` command

```sh
swan run helloswan               # build and run
swan build                       # an optimized executable
swan install add helloswan       # into ~/.local/bin, with an app menu entry
swan install ls                  # the apps swan installed
swan init helloswan --project    # a plain C project: main.c, headers, swan.c, Makefile
SWAN_DEBUG=1 swan run helloswan  # log each frame and what caused it
```

`swan init` also writes `AGENTS.md`, a short guide for coding agents.

## Themes

Every app has all 30 themes. Pick one in the code, let people switch while it runs, or set
`SWAN_THEME`:

[![Theme studio cycling through the built-in themes](docs/gallery/swatches.gif)](examples/swatches.c)

## Examples and showcase

[Examples](examples/) are short, self-contained programs. Start with
[counter](examples/counter.c) for buttons and state, or see [search](examples/search.c)
for text input, [packing](examples/packing.c) for scrolling and [swatches](examples/swatches.c)
for themes.

And when you want to go further, there is the [showcase](showcase/). Click a picture for its
source:

| | |
| :---: | :---: |
| [![Four-track sequencer playing a song](docs/gallery/daw.gif)](showcase/daw.c)<br>**Sequencer**: four tracks and a song ([code](showcase/daw.c)) | [![Processes as orbs, beside a list of the largest ones](docs/gallery/nebula.png)](showcase/nebula.c)<br>**Nebula**: an out of this world process monitor ([code](showcase/nebula.c)) |

[![A swan folded from glass, reflected in a lake](docs/gallery/swan.gif)](showcase/swan.c)

**Swan**: the logo in glass, drawn by a shader inside of a sw_div element ([code](showcase/swan.c))

There is also a [code editor](showcase/editor.c), a
[system monitor](showcase/swan-monitor.c) made of the glass swan, a
[Mandelbrot explorer](showcase/fractal.c), [60,000 particles](showcase/sparks.c), a
[shader gallery](showcase/shaders.c), a [system dashboard](showcase/dashboard.c) and a
[process monitor](showcase/processes.c).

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
