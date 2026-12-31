# Swan showcase

These apps use the checkout in the parent directory. Run the commands here
or use `make showcase` at the repository root to build them with sanitizers.
For smaller examples of individual features, see [Learn Swan](../examples/).

## [System dashboard](dashboard.c)

`../cli/swan run dashboard`

Watch CPU, memory, network and load history alongside per-core usage and
local disk space. The dashboard shows CPU temperature when it finds a
supported sensor. The cards rearrange to suit the window's width and scroll
when they don't fit. A very small window shows only the CPU load.

## [Process monitor](processes.c)

`../cli/swan run processes`

Filter Linux processes by name or PID. Sort by CPU or proportional set size
(PSS), which divides the cost of shared pages among processes. A dash means
the reading is unavailable. Add names to compare totals across processes.
The comparison list is stored in `~/.swan-monitor-compare`. This app reads
live data from `/proc`, so the gallery omits its screenshot.

## [Theme picker](swan-themes.c)

`../cli/swan install add swan-themes`

Choose the theme of every Swan app that doesn't have one of its own. The arrow
keys and the mouse show a theme in the window, on ordinary controls. **Enter**, a
double click or **Apply** uses it, and running apps change at once. Type to search.
The pond behind the theme's name is a shader. It is optional: without the shader tools
or Vulkan the picker works all the same, and the name is on a plain background.

[![Themes as cards, beside controls and a shader in the selected one](../docs/gallery/swan-themes.png)](swan-themes.c)

There are two choices, a light theme and a dark one, such as gruvbox-light and nord.
A theme you use becomes the one of its kind. **Light** and **Dark** switch between the
two, and make GTK apps, browsers and web pages light or dark as well:

```sh
swan-themes set nord           # use this theme: as it is dark, it's the dark choice
swan-themes set gruvbox-light  # and this is the light one
swan-themes toggle             # nord again; or say dark, or light
swan-themes mode               # print light or dark
swan-themes current            # print the theme in use
swan-themes list
swan-themes unset              # give up the choice, and follow the desktop
```

Until you choose both, the other one is of the same family, such as gruvbox for
gruvbox-light, or else Swan's own `light` or `dark`. The choices are in
`~/.config/swan/theme-pair.toml`.

It keeps out of the way of other programs that set themes:

- With [Omarchy](https://omarchy.org), Swan apps follow its theme, and `light`, `dark` and
  `toggle` leave that alone. `set` is how to use a theme of Swan's instead, for Swan apps
  only, and `unset` goes back to Omarchy's.
- Elsewhere, other apps are told through `gsettings`: `color-scheme`, and `gtk-theme` if
  that is `Adwaita` or `Adwaita-dark`. Any other `gtk-theme` stays. Without `gsettings`,
  only Swan's theme changes.
- Settings only change when you run a command or click, never in the background.

To add a theme, put a folder with an Omarchy `colors.toml` in `~/.config/swan/themes/`.
The theme in use is in `~/.local/state/swan/current/`. `XDG_CONFIG_HOME` and
`XDG_STATE_HOME` move these.

## [Code editor](editor.c)

`../cli/swan build editor && ./editor ../src`

Open files from a folder, with colours for C, Python, JavaScript, Rust, Go,
shell and CSS, line numbers, and undo for each file. It is one `sw_textarea`
with `sw_highlight`, beside a label with the numbers. **Ctrl+S** saves,
**Ctrl+F** finds, **F3** goes to the next match, **Ctrl+Tab** changes file,
**Ctrl+W** closes it and **Ctrl+B** hides the list. If you close the window
before saving, your text is kept beside the file, in `NAME.unsaved`.

[![A C file with its keywords coloured, beside a list of files](../docs/gallery/editor.png)](editor.c)

## [Four-track sequencer](daw.c)

`../cli/swan run daw`

Install the development files for `libpulse-simple`. Press **Play**, jump to
a section, edit the pattern or mute a track. The audio thread synthesises
the instruments. Swan draws the waveform and caches track panels. Playback
runs silently if no PulseAudio or PipeWire Pulse server is available.
Screenshots skip audio setup.

[![Four tracks, song sections and the master waveform](../docs/gallery/daw.png)](daw.c)

## [Glow](glow.c)

This experimental shader needs Python 3, Slang and Vulkan development
headers to build. On Arch, install the tools with
`sudo pacman -S --needed python shader-slang vulkan-headers vulkan-icd-loader`.
Seeing it requires a working Vulkan 1.1 driver with compute support. Without
one, the app runs with an empty space where the glow would be.

From this folder, run `../cli/swan run glow --watch`. Pause the glow and
use Prev and Next to compare themes at the same point in the pulse.
Reset returns to the starting radius. The swatches show primary, secondary,
accent, success, warning and error in that order.

[![Glow and controls in twelve themes](../docs/gallery/glow.png)](glow.c)

## [Shader gallery](shaders.c), [Mandelbrot](fractal.c) and [Sparks](sparks.c)

`../cli/swan run shaders`

A scrolling page of shaders with widgets over them, a Mandelbrot set to explore
with the mouse or **W A S D**, **Q** and **E**, and 60,000 particles that follow
the pointer. They need the same tools as Glow.

## [Swan](swan.c)

`../cli/swan run swan`

The logo as a folded glass bird on a lake, traced by one shader. The pointer
carries a lamp. Drag to walk around the swan, and click or press Space to
scatter its facets. It needs the same tools as Glow.

[![The logo in glass, reflected in a lake](../docs/gallery/swan.png)](swan.c)

## [Swan monitor](swan-monitor.c)

`../cli/swan run swan-monitor`

The swan as a system monitor. Each facet is a glass gauge: the neck is CPU,
the wing memory, the body disk, the head temperature, the beak network and the
tail battery. CPU load raises the waves, traffic falls as rain, heat reddens
the moon, and each core is a firefly that climbs as it works. A facet turns
red when it needs attention.

The moon tells the time, if you look for long enough. (The sunlight on it is
the minute hand, and the bright young crater is the hour.)

The GPU draws the scene, and ordinary Swan widgets float on it: the words, the
buttons, and the graphs on see-through panels. Point at a facet or a graph,
and a label drawn by Swan follows the facet as it moves. Click to keep it.
Drag to turn, and click the water or press Space to scatter the swan.
Screenshots use invented readings. It needs the same tools as Glow.

[![Facets filled to their readings, with fireflies and rain](../docs/gallery/swan-monitor.png)](swan-monitor.c)

## [Nebula](nebula.c)

`../cli/swan run nebula`

Every process is an orb, sized by its memory (PSS or RSS) or its CPU, and
packed together with a little physics. Busy ones glow and pulse. Programs with
the same name share a colour from the theme and drift together. Below them, a
heatmap shows every core over the last minute.

Click an orb to inspect it, drag to pan and scroll to zoom. The arrow keys step
through processes by size, **W A S D** pans, **+** and **-** zoom, **F** fits
everything, **M** changes what sizes mean, **C** colours by heat and **Space**
pauses. Screenshots use invented processes. It needs the same tools as Glow.

[![Processes as glowing orbs, with one selected, above a heatmap of the cores](../docs/gallery/nebula.png)](nebula.c)

### Shader colours

`f.theme` exposes Swan's sRGB colours in camel case. For example,
`sw_c.base_100` becomes `f.theme.base100`. The shortcuts `f.primary` and
`f.accent` still work. Try replacing `f.theme.glow(intensity)` with
`mixOKLab(f.theme.base100, f.theme.success, intensity)` and saving.

The glow ramp starts at the window background, blends through a halo
tinted by secondary and primary, then reaches a bright core on dark themes
or a dark core on light themes. The GPU builds 256 samples when the palette
changes or the buffer grows. Sampling the ramp clamps intensity to 0–1.

`mixOKLab(a, b, t)` interpolates perceptually. `lighten(rgb, amount)` and
`darken(rgb, amount)` adjust OKLab lightness. `saturateColor(rgb, 0.2)`
increases chroma by 20%. Conversion pairs are `toOKLab` / `fromOKLab` and
`toOKLCH` / `fromOKLCH` (hue in radians). Out-of-gamut colours lose chroma
at constant lightness and hue to fit sRGB.

To move the shader out of C, cut the entire `float4 main` function into
`glow.slang` next to `glow.c`. Replace the whole macro invocation with
`SW_SHADER_FILE(glow, "glow.slang");`. The draw call stays the same.
Both forms embed the compiled shader in the executable.

### Presentation

Swan places the shader on a Wayland subsurface below the window and
leaves a hole for it, so scroll views clip it and widgets can cover it.
Its input region is empty, so the window still handles input.
Slang writes directly to an RGBA8 swapchain image when supported.
For BGRA8 swapchains Swan can instead copy the compute result into the
image on the GPU. Both paths avoid reading shader pixels back to the CPU.

Headless screenshots use the canvas. Swan also uses it inside `sw_clip`,
over anything but one plain colour, such as a rounded corner, and on systems
without a compatible presentation queue, compositor or swapchain.
These paths still require Vulkan compute. Use `SWAN_DEBUG=1` to log
swapchain creation. To compare paths, set `SWAN_SHADER_PRESENT=transfer`
to skip storage images or `SWAN_SHADER_PRESENT=canvas` to disable child
surfaces.

The app moves its own clock in `step`, so that it can pause, and
`sw_shader_at` gives the shader the same seconds as the progress meter. A
plain `sw_shader` that uses `f.time` needs neither: it moves by itself.

From the repository root, `make test-shaders` checks both source forms,
diagnostics and CPU-only linking. The test also needs ImageMagick.
`make test-presentation` starts a private headless Sway compositor and
compares two live regions with a screenshot. It requires Sway, grim,
ImageMagick and a GPU capable of Vulkan Wayland presentation with BGRA8
transfer support.
