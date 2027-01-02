<h1 align="center">
  <img src="docs/figures/swan-logo.svg" width="120" alt=""><br>
  Swan
</h1>

<p align="center">
  <b>Small, efficient, native Linux apps in plain C, with Tailwind-like layout and built-in theming</b>
</p>

<p align="center">
  <a href="examples/player.c"><img src="docs/gallery/player.png" width="776" alt="A music player's controls, in a dark blue theme and a light one"></a>
</p>

<p align="center"><i>Made with Swan: <a href="examples/player.c">one small C file</a> in two of the built-in themes, Catppuccin and Latte.</i></p>

## A tiny example

```c
#include "swan.h"
#include <stdio.h>

void draw(sw_ui *ui, void *data) {
    (void)data;
    char btn_text[32];
    int *clicks = sw_state(ui, int);
    snprintf(btn_text, sizeof btn_text, "Clicked %d", *clicks);
    sw_div(ui, sw_s.items.center) {
        sw_label(ui, "Hello, Swan!");
        if (sw_btn(ui, btn_text)) {
            *clicks += 1;
        }
    }
}

int main(void) {
    return sw_run(&(sw_app){ .name = "hello", .draw = draw });
}
```

<img src="docs/gallery/hello.png" width="118" alt="A small window that says Hello, Swan! above a button, which says Clicked 3">

## Learn it with the Swan book

You only need to know a little C, and it is easy to get started. Download the swan cli and build your first app in 30 seconds.

[![Four pages of the Swan book, with code beside the window it makes](docs/gallery/book.png)](https://osigurdson.github.io/swan/book.pdf)

**[Read the Swan book](https://osigurdson.github.io/swan/book.pdf)** (PDF). It starts with your first window and goes one
small step at a time, with a picture of what each step makes. It covers layout, themes,
controls, reading the system, drawing with shaders and installing your finished app.

## Why Swan?

- **Simple** - Define your app directly in C
- **Lightweight** - Apps are tiny and self-contained, for Wayland. The components that an app
  doesn't use aren't in it, so they add nothing to its size
- **Built-in layout and theming** - Tailwind-like layout, with 30 built-in themes
- **Shaders when you want them** - Draw with the GPU. Apps that don't use it need no GPU,
  drivers or the associated memory overhead
- **Get started quickly** - Download the `swan` command and have a working app in 30 seconds

## Install

```sh
curl -fsSL https://osigurdson.github.io/swan/install.sh | sh
```

Swan comes compiled, for x86_64 and ARM (aarch64), so only your app is compiled here. It needs glibc 2.35 or
later, as in Ubuntu 22.04 and Debian 12. On anything else, [build it from source](#building-swan). Then make an app:

```sh
swan doctor                  # checks that you have what apps need to build
swan init helloswan          # helloswan/ with helloswan.c and editor setup
cd helloswan
swan run helloswan --watch   # updates the window when you save helloswan.c
```

Usually nothing is needed on Wayland desktops (Swan does not support X11). If something is missing, `swan doctor` gives you the
command to install it.

`--watch` builds without sanitizers, so that a change shows sooner. Plain `swan run` has them, and so does
`swan run --watch --sanitize`.

To look something up, `swan agent docs` lists the topics, and `swan agent docs input` or `swan agent docs sw_btn`
says more. It is as good for people as for agents.

`swan init` also writes `AGENTS.md`, a short guide for coding agents, and `.clang-format`, Swan's code
style, unless the folder already has one.

### In a project of your own

Swan is also one C file, as SQLite is. Copy `swan.c` and `swan.h` into your project, and `swan-icons.h` if you want icons.
They are in `swan-VERSION-amalgamation.tar.gz` in each [release](https://github.com/osigurdson/swan/releases), and in the
folder that `swan path` prints.

```sh
cc -O2 -o myapp main.c swan.c -lwayland-client -lxkbcommon -lm
```

`swan init --project` makes a folder with these, a Makefile and a starter app, which builds without the `swan` command.

## Themes

Every app has all 30 themes. Pick one in the code, let people switch while it runs, or set
`SWAN_THEME`. An app that doesn't pick follows the desktop's theme as it changes: the one chosen
with [swan-themes](showcase/README.md#theme-picker), or else [Omarchy](https://omarchy.org)'s.
`swan-themes toggle` goes between the light theme and the dark one you chose.

Themes carry through to shaders too. A shader reads your theme's colors, such as `f.theme.primary`, so
when the theme changes, the shader changes with the rest of the window. The ripples below are one:

[![Themes as cards, with controls and a rippling shader that change to the selected one](docs/gallery/swan-themes.gif)](showcase/swan-themes.c)

## Examples and showcase

[Examples](examples/) are short, self-contained programs. Start with
[counter](examples/counter.c) for buttons and state, or see [search](examples/search.c)
for text input, [packing](examples/packing.c) for scrolling and [swatches](examples/swatches.c)
for themes.

And when you want to go further, there is the [showcase](showcase/). Click a picture for its
source:

| | |
| :---: | :---: |
| [![Four-track sequencer playing a song](docs/gallery/daw.gif)](showcase/daw.c)<br>**Sequencer**: four tracks (no shaders required) ([code](showcase/daw.c)) | [![Processes as orbs, beside a list of the largest ones](docs/gallery/nebula.png)](showcase/nebula.c)<br>**Nebula**: an out of this world process monitor ([code](showcase/nebula.c)) |

[![A swan folded from glass, reflected in a lake](docs/gallery/swan.gif)](showcase/swan.c)

**Swan**: the logo in glass, drawn by a shader using Swan's layout and theming. Shaders work seamlessly in Swan apps and can even be defined in the same file.([code](showcase/swan.c))

There is also a [code editor](showcase/editor.c), a
[system monitor](showcase/swan-monitor.c) made of the glass swan, a
[Mandelbrot explorer](showcase/fractal.c), [60,000 particles](showcase/sparks.c), a
[shader gallery](showcase/shaders.c), a [system dashboard](showcase/dashboard.c) and a
[process monitor](showcase/processes.c). [swan-themes](showcase/swan-themes.c) picks the theme
of all your Swan apps.

Both directories build against this checkout through `.swan-local`:

```sh
(cd examples && ../cli/swan run counter --watch)
```

## Building Swan

```sh
git clone https://github.com/osigurdson/swan
make -C swan install
```

Needs a C compiler, Python 3, `wayland-client`, `xkbcommon`, `wayland-protocols` and `wayland-scanner`. liburing is
included.

Apps need io_uring: Linux 5.11 or later, and not blocked by the `kernel.io_uring_disabled` sysctl or a
container's seccomp profile. `swan agent shot` works without it.

```sh
make            # .build/libswan.a and compile_commands.json
make test       # canvas, text and theme tests, with sanitisers and golden images
make check      # exports match the headers, and apps leave out unused components
make examples   # learning examples with sanitizers (examples-release for optimised builds)
make showcase   # larger apps, skipping those whose tools or libraries are missing
make test-shaders test-presentation  # shaders (needs slangc, Vulkan, ImageMagick; the second also Sway, grim and wl-clipboard)
make test-volume  # against a private PipeWire (needs pipewire-pulse, wireplumber, pactl and bwrap)
make dist       # the library, headers, templates and sources for this version, in .build/dist/
make package    # the release archives, for this kind of processor and with swan.c, in .build/release/
make install    # the swan command and this version: ~/.local, or /usr/local as root
make golden     # rewrite golden images after a deliberate visual change
make format     # clang-format; format-check only reports
make gallery    # refresh the screenshots with swan agent shot (needs libpulse-simple and ImageMagick)
```

The `swan` command is C as well, in `cli/`. `cli/swan` compiles it when it has changed, and runs it.
`make install` copies everything, so run it again after changing the command or the library, or use
`cli/swan` directly. With `--watch`, saving a file in `src/` or `include/` rebuilds both the
library and the app.

GitHub compiles the releases, on Ubuntu 22.04, and signs what it made. To check that an archive is one of them:

```sh
gh attestation verify swan-0.2.0-linux-x86_64.tar.gz --repo osigurdson/swan
```

## Licences

Swan is [MIT licensed](LICENSE). Every app also contains third-party work: the
[font](fonts/OFL.txt) and its [icons](fonts/NERD-FONTS-LICENSE.txt), the
[theme colours](third_party/themes/THEMES-LICENSES.txt), and Wayland protocol code. Apps that use
`swan-icons.h` contain [Lucide icons](third_party/lucide/LICENSE), and those with a `sw_img` contain
[stb_image](third_party/stb/LICENSE), which is in the public domain. If you give your app to
other people, include their notices. The comment at the top of `swan.c` has the first three,
`swan-icons.h` has the icons' own, and each protocol's notice is above its code in the same
file, so shipping a copy of `swan.c` with the app covers all of them. It is in the folder that `swan path` prints.
