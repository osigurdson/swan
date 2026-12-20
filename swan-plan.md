# swan: plan

Status (2026-12-13): the `layout-themes` branch is merged into `main` (fast-forward, not
pushed). It turns swan from a panel library into one that also makes small apps: nestable flex
layout, Tailwind-flavoured styles, DaisyUI-flavoured themes, new widgets, frame pacing and a
headless test harness. The sections below "Pick up here" still describe the API before this
branch; updating them is the first job (see "Next steps").

## Pick up here: the layout-themes branch

### Command help (19 December 2026)

`swan help` lists the commands. `swan help run`, `swan run --help` and
`swan run -h` show the same command page. Help works without an installed
library and leaves project files alone. Local checkout selection is internal.
The CLI honours existing `.swan-local` files but no longer creates them.
To add an app, save it as `NAME.c` in the project folder and run `swan run NAME`.
The `init` command still provides a starter or a bundled example.

### Dotted graphs (19 December 2026)

`swan_graph` accepts `SWAN_DOTTED`. The process showcase uses it for CPU
and memory history. Graphs and waveforms share physical dot geometry in
`components/dots.h`. Dense graphs preserve each column’s peak. Custom
drawings can use `canvas->track` for the theme's `SWAN_BASE_300`.

### Linux system readers (19 December 2026)

`swan-system.h` uses `swansys_*` for functions and structs. It exposes CPU (aggregate and per
logical CPU), memory and swap, battery, uptime and load, process snapshots,
network and block device rates, filesystem usage and sensor temperatures.
Readers run synchronously on the calling thread. Apps choose specific devices
and paths and can move slow reads to a worker. Rates use monotonic time.
State belongs to the caller. Process CPU and cached PSS follow PID and start
time across sorts. PSS reads are opt-in and the process showcase schedules them.

The process showcase discovers a CPU sensor at startup and shows Celsius
beside CPU usage when a reading is available.

The two headers share one `swan.c` and one library. Each system function lives
in a separate archive member. The CLI and generated Makefile use section
garbage collection for the amalgamation. `make check` tests both link paths.

### Initial input focus (19 December 2026)

The search example uses `SWAN_AUTOFOCUS`. The first marked field in the
first rendered frame gets focus once. Subsequent draws respect clicks,
Tab and Escape. Other fields retain the default of no initial focus.

### Café dashboard (19 December 2026)

`examples/dashboard.c` demonstrates a header, sidebar, scrolling queue and
footer with a single source of state. Orders move from New to Brewing to
Ready. Serving a drink removes the ticket and updates the totals. The
example uses in-memory sample orders and the footer cycles themes.

### Learning examples and showcase (19 December 2026)

`examples/` teaches individual features. `showcase/` holds complete apps
(process monitor and sequencer). The packing list is a learning example for scrolling. Both use the local checkout. The new
apps stay in the repository. The six existing CLI examples are unchanged
as a set. `make gallery` captures deterministic screenshots for the READMEs.
`../swantest` remains a scratch area. Quill stays there as a text editing experiment.

### Vertical scrolling (19 December 2026)

`SWAN_OVERFLOW_Y_AUTO` on a bounded column clips its children and reserves
a 12 px gutter only when needed. Wheel and touchpad events go to the innermost
column under the pointer that can move. The thumb supports dragging and the
track supports paging. Tab reveals focused fields. A column's scoped ID keeps
its position while present. Changing its key resets it.

A 1,000-row headless test (4,002 nodes, 960 × 540 at 2x, 100 scrolling frames)
averaged about 3 ms CPU per frame on this machine. Layout still visits every
row. Virtual lists and horizontal scrolling remain future work.

### Fitted windows and screenshots (19 December 2026)

Zero dimensions fit the first layout after polling. Later updates keep the
configured size. Watch restarts still honour saved sizes. `swan shot NAME`
or `SWAN_SHOT=out.png ./NAME` renders the content without a compositor.
The built-in PNG writer uses stored deflate blocks. Scale and poll count
are optional. Both generated agent guides include the screenshot check.

### Tailwind 4 styles (19 December 2026)

The initial 0.1.0 release includes these styles. Swan uses 4 px units for width, height, padding and gaps. Append `_PX` for
pixel values. Text and named corner radii follow Tailwind 4. Keep 8 px gaps
and window padding, 14 px labels and compact widgets for panels.

### Window decorations (18 December 2026)

Swan requests server-side decorations via xdg-decoration. Without that
protocol or in client-side mode, Swan draws a themed 32 px title bar above
the app and handles window controls, move, resize and the window menu.
Fullscreen hides the bar. Layout, pointer coordinates and watch sizes
remain relative to the content.

### Disabled buttons (17 December 2026)

`SWAN_DISABLED(condition)` mutes a button without changing its layout or
identity. Disabled buttons ignore hover, presses and pending clicks. Changes
repaint cached buttons even when the cache version stays the same.

### Window name (17 December 2026)

When `.name` is NULL, Swan uses the basename of argv[0] for both the window
title and app ID. If unavailable, it falls back to "swan".
With no `.draw`, Swan displays that name in a centered box.

### Responsive layout (17 December 2026)

During draw, `swan_window_rect(ui)` returns the current window bounds in
logical pixels before root padding. Apps choose when to collapse optional
content. The monitor in `showcase/processes.c` uses this to switch between history
graphs and a compact CPU and memory summary.

### Single-line text input (17 December 2026)

`swan_input(ui, buffer, capacity, ...)` edits the app's NUL-terminated UTF-8
buffer during draw and returns true on edit. `swan_input_submitted(ui)` reports
Enter for the last field. See `examples/search.c`. Swan owns focus, caret,
selection and horizontal scrolling. Key events carry the field's scoped ID.
The editor never keeps the app's pointer between frames.

Wayland keyboard events use libxkbcommon. Swan subscribes when a field first
appears. Clipboard transfers use the Wayland data device and are limited to
one line and PIPE_BUF bytes. Code point editing, no IME or compose handling yet.
The release blink example grew from 96 to 108 KiB on this machine. A future
size pass could isolate keyboard support for apps without fields.

### Button identity (17 December 2026)

Buttons, rows and columns use their source file and line within the parent scope.
Repeated calls at one site use occurrence order. Direct `_with` calls share a site
per kind. Wrap dynamic items or repeated helpers in `swan_key(ui, item.id)` with
a stable uint64_t unique among siblings. Keys add no layout node. A missing
button cancels its press. Damage snapshots still compare nodes in layout order.
Headless tests cover conditional siblings, reorder, removal and nested keys.

### What the branch did

Written in one evening session, tried by hand in Hyprland (dashboard, DAW, focus timer,
hello) and covered by headless tests (layout numbers, golden images in every theme).

- **Layout** (`src/layout.c`, about 200 lines, no drawing): nestable rows and columns as
  blocks, `swan_row(ui, ...) { }` and `swan_col(ui, ...) { }`, written as a for loop that runs
  once (like `wl_list_for_each`). `draw` builds a tree; swan measures (children first),
  arranges (parents first) and then paints (`src/ui.c`). `src/swan.c` keeps only the window,
  input and the poll loop.
- **Styles**: optional `SWAN_*` arguments on every widget and container, in strict C11 (an
  extra comma from the macro makes an empty list legal). Size `W`, `H`, `W_FULL`, `H_FULL`;
  space `P`, `PX`, `PY`, `GAP`; flex `GROW`, `FLEX_1` (grows from zero, so siblings share
  equally); alignment `JUSTIFY_*`, `ITEMS_*`, `CENTER`; look `BG`, `TEXT`, `BG_RGB`, `TEXT_RGB`,
  `ROUNDED`, `ROUNDED_FULL`, `FONT_BOLD`, `TEXT_XS` through `TEXT_2XL`; widgets `SM`, `LG`, `OUTLINE`, `GHOST`.
- **Themes** (`src/themes.c`): `enum swan_color` with DaisyUI roles (`PRIMARY`, `BASE_200`,
  `SUCCESS`, ... each with a `_CONTENT` text colour, plus `MUTED`). Twelve built in: dark
  (default), light, nord, dracula, catppuccin, latte, gruvbox, solarized, tokyo-night,
  rose-pine, everforest, synthwave. Picked by `app.theme`, `app.custom_theme` or `SWAN_THEME`;
  switched at runtime with `swan_set_theme` (from the next frame). A WCAG contrast test checks
  every theme.
- **Core** includes rows, columns, spacers, labels, buttons and progress bars.
  The battery, graph and waveform live in `components/` and use only `swan.h`.
  `make check` checks four linked apps for unwanted component symbols.
- **Custom drawing** uses `swan_space` for fixed logical sizes or `swan_custom`
  for layout-dependent sizes. The latter copies the component's data into the
  frame arena and calls its painter after layout with a clipped, local canvas
  in physical pixels. Waveform reduction (at most 2048 min/max pairs) stays in
  the component. Waveforms default to a continuous trace. `SWAN_DOTTED` draws
  2×2 dots on a 3 px grid without adding font glyphs. `SWAN_FILLED` mirrors
  peaks around zero. The showcase DAW uses both for its Master display.
- **Frames**: pointer motion redraws only when the button under it changes; frames wait for
  the compositor's frame callback and are capped at 30 a second.
- **CLI**: `swan build` is optimised by default (`--debug` for sanitizers); `--watch` keeps
  the window size across restarts (`SWAN_SIZE_FILE`); `swan-pkg: NAME` in a comment links a
  system library through pkg-config (the DAW uses `libpulse-simple`).
- **Tests**: `tests/ui-test.c` (layout numbers from `native-c-ui-layout-plan.md`, renders in
  every theme, theme switching, contrast) and `tests/example-test.c` (renders an example's
  first frame against `tests/golden/example-NAME.png`; the dashboard so far). `make golden`
  rewrites the images; look at them before committing.
- **Examples**: `examples/monitor.c` (a system monitor) and `examples/dashboard.c` (header,
  sidebar, content, footer, theme picker).

### Decisions made, and why

- **Tailwind for layout, DaisyUI for colour.** Agents and web developers already know the
  vocabulary; theme roles keep apps from hard-coding hex values, so every app follows the
  user's theme.
- **Our own small layout engine, not Clay.** The core needs about 30 style names and two
  loops. Clay would bring wrapping, scrolling and floating elements but thousands of lines
  and its own API; since apps only see `swan_*`, it could still go underneath later.
- **Only blocks for containers.** `swan_row_begin`/`swan_col_begin` macros were removed so there's
  one way to write a row. `swan_row_end`/`swan_col_end` stay public for leaving a block early
  (close it, then `return`); `swan_row_begin_with` and the other `_with` functions stay for
  other languages.
- **Defaults like Tailwind**: items stretch (text sits at the top of its box); rows that mix
  labels, buttons and icons say `SWAN_ITEMS_CENTER`. Containers have an
  8 px gap by default. Text takes the `_CONTENT` colour of the nearest background.
- **Sizes**: progress bars, graphs, waveforms and `swan_space` keep their own size
  under stretch, as CSS does for `<progress>` and `<img>`.
- **Drawing happens after `draw` returns**, so `swan_space` returns `{ 0, 0, w, h }` and
  custom drawing is relative to it.
- **Audio stays out of swan.** Apps use a sound library on their own thread (the DAW uses
  PulseAudio's simple API); `swan-pkg:` makes that a one-file app.
- **Swan will always render on the CPU** into Wayland shared memory. GPU backends,
  including optional ones, are out of scope. Keep memory use low and rendering fast
  by reusing buffers and repainting only what changed. Measure both memory use and
  frame time when evaluating rendering changes.

### Cached rows and columns

- `SWAN_CACHE(version)` opts a container into partial painting. A changed parent
  covers its descendants. A changed child can repaint on its own. Each shared
  buffer keeps node geometry, versions and button state, with no extra pixel copy.
- Repaint damaged rectangles in paint order, including their backgrounds. Clip
  cached contents at the container boundary. Fall back to a full repaint on
  structural changes, moving cache boundaries, new buffers or too many rectangles.
  Switching buffers reports full surface damage because Wayland compares against
  the most recent commit. See README.md for the app contract.
- The showcase DAW caches each track with nested meters and groups of
  four steps. In a 96-frame headless run at 1.5x with a step every other frame,
  CPU time fell from about 2 ms to 0.8 ms per frame. This excludes sound and
  the compositor. No change to polling or the frame cap.

### Measured

- GCC 16 with `-ftree-vectorize` on canvas.c cleared a 400 × 300 buffer in about
  13 µs versus 40 µs at plain `-O2` (15,000 repeated clears, no Wayland).
  The redraw timer also sleeps while both buffers are busy. A Wayland release
  wakes the loop, and app polling keeps its own schedule.

- Release examples: 124 to 128 KB with scrolling (previously 120 to 124 KB). Private memory about 300 KiB; the pixel
  buffers are shared memory (width x height x 4 bytes each, one or two of them).
- A dashboard frame: 0.9 ms at 1x, 2.9 ms at 2x (after rounded fills stopped computing a
  square root for every pixel; was 2.0 and 7.9 ms).
- The DAW (740 × 600, release objects, 150 headless frames with the playhead
  advancing) went from 1.48 to 0.79 ms at 1x, 3.14 to 1.62 ms at 1.5x and
  5.38 to 2.78 ms at 2x after splitting solid fills from corner blending.
  This excludes audio and Wayland. The final frames matched at all three scales.

### Next steps

1. **Update the docs.** `layout-themes` is merged into `main` (2026-12-13). Update the
   rest of this file (sections 4, 5, 7 and 8, and the v1 non-goals, which still say "no layout
   engine" and "no theming") and `native-c-ui-layout-plan.md` (still `ui_*` names; steps 2 to
   6 and milestone T are largely done; shrink, min/max, margins and text wrapping were deferred
   on purpose).
2. **Measure partial repaints** with more apps using `SWAN_CACHE`. See the
   cached rows and columns section above.
3. **Widget gaps found tonight**: a slider (the DAW uses - and + buttons); left-aligned button
   text (sidebars); margins (`SWAN_M`), today done by wrapping in a padded container; "..."
   when a label doesn't fit, and text wrapping; a button with both a fill and an outline (the
   DAW's playhead). The battery
   always uses `BASE_CONTENT`, so it doesn't match on a coloured background.
4. **Hyprland moves restarted windows** back to the focused monitor under `--watch`. Wayland
   apps can't place windows; the CLI could save and restore the window with `hyprctl` (the
   library stays compositor-neutral), or use a window rule.
5. **Phase 3 is still the north star**: a layer-shell surface so the clock pill sits on the
   screen edge and replaces Waybar.

### Getting going

```sh
cd ~/dev/scratch/swan && git switch layout-themes
make && make test && make check && make examples   # all should pass
cd examples && swan run dashboard --watch          # or monitor, battery, blink, cpu
SWAN_THEME=nord swan run monitor                   # any theme, no rebuild
SWAN_DEBUG=1 swan run dashboard                    # log each frame and what caused it
SWAN_DEBUG=layout swan run dashboard               # print the laid-out tree each frame
cd ../showcase && ../cli/swan run daw              # needs libpulse-simple
```

The smallest app:

```c
static void draw(struct swan_ui *ui, void *state)
{
	(void)state;
	swan_row(ui, SWAN_P(2), SWAN_ITEMS_CENTER, SWAN_BG(SWAN_BASE_200)) {
		swan_label(ui, "Hello");
		swan_spacer(ui);
		if (swan_button(ui, "OK", SWAN_BG(SWAN_PRIMARY))) {
			/* ... */
		}
	}
}
```

### Friction log

Add a line per awkward moment while writing apps: what you tried, what got in the way, and the
workaround. This list decides what comes next.

- A row inside a row with no styles looks like one long row: nesting only shows with a
  background, padding or a column. `SWAN_DEBUG=layout` shows the real tree.
- A label next to a two-line column sat between the lines while rows centred their items;
  fixed by making items stretch the default, like Tailwind.
- Two spacers don't centre a clock in a bar unless both sides are the same width; use two
  `SWAN_FLEX_1` groups around it (the bar in `tests/ui-test.c`).
- Twelve theme buttons in one row overflow the window: no wrapping, so the dashboard cycles
  themes and the swatches example shows a grid of three per row.
- The DAW's volume and tempo need - and + buttons: no slider.

## 1. What swan is

swan is a small C library for Wayland panels: status bars, OSDs, and small config popups that
sit on a screen edge. It is aimed at someone building a panel with an agent, and it should
be lighter than Quickshell. Panels are short programs, ideally under 100 lines.

It starts as a regular window (phase 0) and becomes a panel on a screen edge in phase 3.

## North star: replace the Waybar clock pill

The long-term test of swan is replacing the clock button in the current Hyprland setup, which
today is Waybar plus Python scripts (`~/.config/waybar/config`, `scripts/battery-clock.py`,
`scripts/clock-hover.py`). If swan can do that in one small C app, it does its job.

What it does today:

- **The pill.** 58 x 27 px, top-right corner, doesn't reserve space. A fully rounded, 70%
  opaque dark pill showing `HH:MM` in JetBrains Mono Nerd Font at 14 px.
- **Battery fill.** The pill's background fills from the bottom up to the battery level. Grey
  normally, green when charging, yellow below 30%, red below 15%. Below 15% and unplugged, the
  whole pill flashes once a second. A small green lightning bolt shows when plugged in.
- **The drawer.** Hovering the pill opens a rounded panel, about 170 px wide, below it, with
  one row each for: the date (click opens a calendar), battery % and charge-limit toggle,
  CPU and memory use, theme mode, night light level, noise level, Audio, Display, and Power
  (with Logout and Restart). Clicking a row runs a command; the rows refresh on timers.
- Today it's rendered at 3x by Pillow and handed to Waybar as a PNG once a second.

What that asks of swan, and where the plan covers it:

| Need | Where |
|---|---|
| Corner anchor, margin, no reserved space | Phase 3 (already planned) |
| Transparent surface, translucent colours, a fully rounded shape | Translucent colours and rounded shapes done (phase 1). Still needed: a transparent window background |
| Text over a level fill, plus a small icon, in one widget | Done: a custom component (`clock_pill` in `examples/battery.c`), using `swan_clip_begin` for the fill |
| Crisp text on a scaled display | Done (phase 1): fractional scale, font rendered at the real size |
| Nerd Font icons (battery, bolt, power) | Question 3: add them to the subset (measured: +32 icons is +7 KB), or draw them as components |
| Flashing once a second, reading battery and time | `poll` (phase 0) |
| Hover drawer | Question 12: grow the surface on hover, without `xdg_popup` |
| Rows that run commands and show slow-to-read status | Question 13: the app must not block `draw` |

The battery, the commands and the status reading belong to the app, not to swan (section 2).
The app is `examples/clock-pill.c` in the swan repo, or lives in the dotfiles and only uses
`swan.h`.

Stages:

1. **Pill only** (next technical step): clock and battery fill, top-right, running next to
   Waybar for side-by-side comparison. The drawing is done; it needs a transparent background
   and a layer surface.
2. **Pill and drawer** (phase 4): all rows working.
3. **Swap** (after phase 4): remove the Waybar `exec-once` line from `hyprland.conf`.

Non-goals for v1:

- No QML, scripting language, or runtime.
- No services (audio, network, tray, notifications). They can come later as separate, optional
  modules.
- No popups or dropdowns (`xdg_popup`). A drawer that grows the panel's own surface is
  different, and is in scope (question 12).
- No multiline editor or rich text.
- No Windows, macOS, or X11. Wayland only.
- No layout engine beyond rows and columns.
- No theming system beyond a palette struct.

Target compositors: Hyprland (primary test target). Other layer-shell compositors (Sway, KDE
Plasma) should work but are untested in v1. GNOME is unsupported because Mutter doesn't
implement `wlr-layer-shell`; swan should say so clearly at startup.

## 2. The rule: library and app stay separate

swan is a library. A panel is an app that uses it. Every phase, including the first, keeps the
two apart, and the build checks it.

| The library (`src/`, `include/swan.h`) owns | The app (`examples/*.c`, users' panels) owns |
|---|---|
| Opening the window or surface | Its name, size, and (later) edge and margin |
| Pixel buffers and drawing | Which widgets to show, in what order |
| The event loop, timers, and input | Its state, and what a click or drag changes |
| Layout and hit testing | Colours it picks, reading the system in `poll`, and how often to poll |
| Default look when the app says nothing | `main()` |

Rules:

- **One header.** An app includes `swan.h` and the C standard library, nothing else from swan.
  `struct swan_ui` is opaque. Apps never see pixels, Wayland objects, or the event loop.
- **No app knowledge in the library.** No sizes, titles, colours or behaviour specific to one
  app in `src/`. If an example needs something swan can't do, the fix is a new public call,
  not a special case.
- **One way in.** The library reaches the app only through `draw` (and any later callbacks
  documented in `swan.h`). The app reaches the library only through `swan_*` calls.

Enforced by the build:

- `src/` builds into `libswan.a`. Examples compile with `-Iinclude` only, so `src/` headers
  can't be included, and link against `libswan.a`.
- `make check` fails if `libswan.a` exports a symbol outside `swan_*` and `swansys_*`. Internal
  functions are `static`, or use a `swan__` prefix and are checked to be absent from `swan.h`.
- An app change (size, colours, layout, behaviour) never needs a change in `src/`. Each
  phase's "done" test includes making one.

## 3. Who it's for

The main user is someone who asks an agent to write a small panel. That shapes the rules:

- The whole API should fit on one screen.
- There should be one obvious way to do each thing.
- Misuse should fail loudly, with a message naming the call and the fix. For example, calling a
  widget outside `draw` should abort with that message, not draw nothing.
- Each example should be under 100 lines, and the example set should cover the common cases,
  so an agent can copy one and modify it.
- A short reference document (`AGENTS.md`-style) lists the API and rules, and is the first
  thing an agent reads.

## 4. Decisions so far

| Area | Decision |
|---|---|
| Naming (2026-11-26) | `struct swan_app` (was `swan_config`) and its `draw` function (was `frame`). If one program gets several windows, the window fields (`name`, size, later edge and margin) move to their own struct and `swan_app` keeps the shared state and `poll`. |
| Name | swan, pending a collision check (question 1). |
| Language | C11, to match mib. |
| Licence | MIT. |
| Boundary | Library in `libswan.a` behind `swan.h`; apps use nothing else (section 2). |
| Model | Immediate mode: a `draw(ui, state)` function runs on each redraw. |
| Surface | A regular `xdg-shell` window first (phase 0), a `wlr-layer-shell` panel in phase 3. |
| Widgets | Labels, buttons, progress bars and shipped components (battery, graph, waveform). Building blocks for your own include space, fill, clip, text and custom drawings. Toggle and slider in phase 2. |
| Layout | Vertical stacking by default; `row_begin`/`row_end` for horizontal groups. |
| Polling | The app reads the system in `poll(state)`, which swan calls every `poll_ms` on a fixed schedule; returning `true` triggers a frame. `draw` only shows the state. Replaced `swan_redraw_in` in phase 0: input-driven redraws made a timer that restarts each frame drift. |
| Redraw after action | When a widget reports an action, swan runs `draw` again straight away, so widgets drawn earlier in the frame show the new state. |
| Fonts | Fonts are a build-time concern. For now there is one built-in font: mib's JetBrains Mono Nerd Font subset (`fonts/default.tvf`, 134 characters, OFL), drawn by mib's `tiny-font.c`. The font data is passed to `tiny_font_open(data, size)`, so an app-chosen font, converted at build time, can be added later without changing the drawing code. |
| Rendering | Software canvas in ARGB8888, shared memory via `wl_shm`. |
| Headless | A backend that renders to PNG so agents can inspect output without a compositor (phase 2). |
| Config | None in v1. Panels are C programs. A declarative file can come later. |

## 5. Public API

`include/swan.h` is the reference. As built:

```c
struct swan_rect { int x, y, w, h; };     /* logical pixels */
#define SWAN_ROW_HEIGHT 32                 /* labels and buttons */

struct swan_app {
	const char *name;                    /* window title and app id; defaults to the executable name */
	int width, height;                   /* logical pixels; 0 fits the initial content */
	void *state;                         /* may be NULL */
	void (*draw)(struct swan_ui *ui, void *state);    /* NULL shows the name in a box */
	bool (*poll)(void *state);           /* optional: reads the system, true on change */
	int poll_ms;
};
int swan_run(const struct swan_app *app);

void swan_row_begin(struct swan_ui *ui);
void swan_row_end(struct swan_ui *ui);

void swan_label(struct swan_ui *ui, const char *text);
bool swan_button(struct swan_ui *ui, const char *text);
void swan_battery(struct swan_ui *ui, int percent, bool charging);       /* shipped component */

struct swan_rect swan_space(struct swan_ui *ui, int w, int h);           /* building blocks */
void swan_fill(struct swan_ui *ui, struct swan_rect r, int radius, uint32_t argb);
void swan_clip_begin(struct swan_ui *ui, struct swan_rect r, int radius);
void swan_clip_end(struct swan_ui *ui);
void swan_text(struct swan_ui *ui, int x, int y, const char *text, uint32_t argb);
int swan_text_width(struct swan_ui *ui, const char *text);
int swan_text_height(struct swan_ui *ui);
```

`SWAN_DEBUG=1` in the environment logs each frame and what caused it (configure, pointer,
button, poll, action), and scale changes.

Misuse aborts with the call's name and the fix: widget calls outside `draw`, unclosed rows or
clips, nested rows or clips, NULL text, negative sizes or radii, `poll` without `poll_ms`.

Likely additions, in rough order of need (decide from the friction log):

| Call or field | Why |
|---|---|
| `swan_clicked(ui, rect)`, `swan_hovered(ui, rect)` | Input for custom components |
| A label colour, and text sizes | The most visible gaps in text |
| A background colour or transparency in the config | The pill needs transparent corners |
| `anchor`, `margin`, `reserve_space`, `enum swan_edge` | Layer-shell (phase 3) |
| `swan_toggle`, `swan_slider`, `swan_close` | Phase 2 |
| Startup errors for layer-shell | Phase 3 |
| Logging: one call that prints to stderr with the panel name as a prefix | Phase 4 |

Keep the API small enough to fit on one screen; prefer a shipped component built from the
building blocks over a new primitive.

## 6. Input and hysteresis

Immediate mode means a widget's hit area comes from the previous frame's layout. Input is
handled in the same frame it arrives, so there is at most one frame of lag, which is usually
invisible.

Slider behaviour, proposed:

- **Dead zone.** A press doesn't start a drag until the pointer has moved about 4 logical
  pixels. A plain click on the track sets the value immediately.
- **Rate limit.** While dragging, the value is reported at most every 33 ms, matching mib's
  frame interval (`APP_FRAME_INTERVAL_MS`), so a slider doesn't hammer whatever it controls.
- **Final value.** On release, the final value is always reported, even if it wasn't sent in the
  last rate-limited update.

The numbers are starting points. They should be constants in one place so they can be tuned.

## 7. Architecture

Layers, bottom up:

1. **Canvas.** ARGB8888 pixels, clip rectangle, rectangle, rounded rectangle, blend, text run,
   glyph blit. Same ideas as mib's `render.c`, but with a canvas struct, not a tuple of pixels,
   width, height and stride.
2. **Font.** Glyph rasteriser and cache, with fixed bounds, as in mib's `tiny-font.c`. The font
   is embedded data, subset and converted at build time with mib's `tools/subset-font.py` and
   `tools/embed-font.py`.
3. **UI.** Immediate-mode widgets, hit testing, the drag state, the frame loop, and timers. It
   doesn't know about Wayland.
4. **Backends.**
   - **Wayland.** An `xdg-shell` window (phase 0), then a layer-shell surface (phase 3), with
     `wl_shm` buffers, pointer, keyboard if any, and output handling.
   - **Headless.** Feeds scripted events and writes a PNG per frame (phase 2).
5. **Public header.** `swan.h`, which only exposes layers 3 and 4's entry points.

Files as built:

- `src/swan.c`: Wayland (window, buffers, scale, pointer), the event loop and `poll` schedule,
  layout, widgets and building blocks.
- `src/canvas.c`: fills, rounded fills, clipping, blending, UTF-8, text, scale conversion. No
  Wayland, so tests use it directly.
- `src/tiny-font.c`: mib's glyph rasteriser, with the font data passed in.
- `components/*.c`: shipped components, built with only `include/` visible.
- `.build/generated/font-default.c`: `fonts/default.tvf` as C data, made by
  `tools/embed-font.py`.

The UI layer isn't separate from Wayland yet; splitting it out is part of the headless backend
(phase 2).

Dependencies:

- `wayland-client`, `wayland-scanner`, and `wayland-protocols` (`xdg-shell`, then
  `fractional-scale-v1` and `viewporter`), as in mib, so mib's protocol rules can be copied.
- `wlr-layer-shell-unstable-v1` (phase 3) isn't in `wayland-protocols`. It comes from the
  wlr-protocols repo and has to be copied into `protocol/`. It refers to `xdg_popup`, so it
  also needs `xdg-shell.xml`. mib doesn't use it, so this part can't be copied from mib.
- `xkbcommon` for keyboard layouts (question 8).
- No other runtime dependencies. PNG output for the headless backend can use
  `stb_image_write.h` from mib's `third_party/stb`, which is public domain.
- Build time: mib's `tools/subset-font.py` needs Python with `fontTools`. Its list of code points
  is hard-coded, so icons a panel needs (Nerd Font glyphs) must be added there.

## 8. Phases

Every phase ends with the library/app checks from section 2 passing. From phase 2 on, each
phase also ends with tests passing and a headless PNG an agent can inspect.

### Phase 0: a button and blinking lights

Get pixels on screen under Hyprland in a regular window, as mib does, so the Wayland setup can
be copied from mib and learned before taking on layer-shell.

Repo setup:

- `.gitignore`, `LICENSE` (MIT), a short `README.md`, and mib's `.clang-format`.
- Makefile targets: `libswan.a`, `blink`, `check` (the symbol check), `format`, and `clean`.
- Build flags: `-std=c11 -Wall -Wextra -Werror`.
- Update `include/swan.h` to the phase 0 subset in section 5, keeping the later calls commented
  out or removed until their phase.

The code:

Status: done. It runs on Hyprland, clicks work, and `make check` passes.

- **Library:** `src/swan.c` (about 900 lines once formatted; most of it is protocol listeners
  that must exist even when they do nothing), built into `libswan.a`.
- **App:** `examples/blink.c` (about 55 lines). It sets the size and title, and draws three
  lights that blink in turn and a button that toggles the blinking.

Why these calls: each one tests one path across the library/app boundary, and together they
cover draw, click, state change and redraw.

| Call | Tests |
|---|---|
| `swan_space` and `swan_fill` | Output: the app chooses what is drawn, and the library draws it. |
| `swan_button` | Input: a click comes back to the app as `true`. |
| `swan_row_begin` / `swan_row_end` | Layout: the library places widgets. |
| `poll` / `poll_ms` | Time: the app reads the clock on swan's schedule, and a change triggers a frame. |

`examples/blink.c`, in short:

```c
static bool poll(void *data)          /* reads the clock; true when the lit light moves */
{
	struct blink *b = data;
	int lit = (int)(time(NULL) % 3);
	if (lit == b->lit)
		return false;
	b->lit = lit;
	return true;
}

static void draw(struct swan_ui *ui, void *data)    /* shows the state; no clock reads */
{
	struct blink *b = data;
	swan_row_begin(ui);
	for (int i = 0; i < 3; i++)
		swan_fill(ui, swan_space(ui, 32, 32), 0, b->on && b->lit == i ? 0xffffcc00 : 0xff333338);
	if (swan_button(ui, "Toggle"))
		b->on = !b->on;
	swan_row_end(ui);
}

/* main: .draw = draw, .poll = poll, .poll_ms = 100 */
```

Lessons from building it:

- A redraw timer that restarts every frame drifts once input causes redraws. Polling on a
  fixed schedule, and redrawing only on change, avoids that.
- When a widget reports an action, the widgets drawn before it show the old state. swan runs
  `draw` once more straight away.
- Without frame callbacks, mouse motion can cause more redraws than the display shows. Add
  frame callbacks (phase 3) sooner if that shows up in `SWAN_DEBUG` logs.

Steps in `swan.c`:

1. Connect, then bind `wl_compositor`, `wl_shm`, `wl_seat` and `xdg_wm_base`. If one is missing,
   print which and return nonzero. Answer `xdg_wm_base.ping` with `pong`, or the compositor
   treats the window as unresponsive.
2. Create a `wl_surface`, then an `xdg_surface` and an `xdg_toplevel` titled with `config->name`.
   Commit, then wait for the first `configure`. Use the size the compositor sends, or the
   config's size if it sends 0 x 0.
3. Use two `wl_shm` buffers from a `memfd`, so swan never draws into one the compositor still
   holds, and recreate them when the size changes.
4. Each redraw: clear, call `draw`, and lay widgets out left to right in a row. Record each
   widget's rectangle for the next frame's hit testing.
5. Wait with `poll()` on the Wayland fd, with a timeout until the next app `poll` call. Redraw
   after input, or when the app's `poll` returns true.
6. Handle `wl_pointer` enter, motion, button and leave events. A button reports true on release
   inside its rectangle, and changes colour on hover and press.
7. Quit on `xdg_toplevel.close`.

Hyprland tiles new windows, so the window fills a tile and the configured size is overridden.
That is fine: layout must use the actual size. To see the requested size, add a window rule
that floats windows titled `blink`.

Done when:

- `./blink` on Hyprland opens a window, the lights blink, and clicking the button stops and
  starts them;
- changing the size, the colours, or the number of lights in `blink.c` works without touching
  `src/`;
- `make check` passes.

### Phase 1: canvas, font and labels

Done so far:

- Drawing split out of `swan.c` into `src/canvas.c` (fill, outline, premultiplied blending,
  UTF-8, text). Font in `src/tiny-font.c`, copied from mib.
- The built-in font: `fonts/default.tvf` and its manifest `fonts/default.json`, copied from mib
  with their licences, compiled in by `tools/embed-font.py` (plain Python, no fontTools).
- `swan_label`, and text on buttons. Buttons size to their text. Labels and buttons share a
  32 px height so they line up in a row.
- `make test` (AddressSanitizer and UBSan): UTF-8 decoding, fills and blending, text width,
  corrupt font data refused, and a golden image (`tests/golden/label-and-button.png`).
  `make golden` rewrites golden images after a deliberate change.

- Building blocks for components (question 11): `swan_space`, `swan_fill` with a corner radius,
  `swan_clip_begin`/`swan_clip_end`, `swan_text`. Rounded fills and clips use a signed-distance
  coverage per pixel, so edges are smooth at any scale. Buttons now have rounded corners.
- The first shipped component, `swan_battery`, in `components/battery.c`.
- `examples/battery.c`: the real battery, fixed levels, and the clock pill as an app-side
  component, filled from the bottom inside a clip like the Waybar one. Golden images of the
  pill at 1x and 1.5x.

Phase 1 is done. Notes:

- Fractional scaling, brought forward from phase 3: `wp_fractional_scale_v1` and
  `wp_viewporter`, with the integer `wl_surface` scale as a fallback. Layout stays in logical
  pixels; drawing converts with `scale_rect`, which keeps touching rects touching. The font is
  rasterised at the real size (21 px at 1.5x). Tested by a second golden image at 1.5x.
- Characters outside the 134 in the subset draw as a replacement box. The pill's battery and
  bolt icons aren't in it yet (question 3).

### Phase 2: more widgets and the headless backend

- Next widgets: `swan_toggle`, `swan_slider` and `swan_close`.
- Slider dead zone, rate limit and final value (section 6).
- Headless backend: takes a scripted list of events (press, move, release, key), fixes the
  clock so output is repeatable, and writes one PNG per frame. How an app is run headlessly is
  question 5.
- Tests: each widget's state change through scripted input. `draw` only reads the state, so
  golden images can set the state directly and skip `poll`.
- Done when: a clock example renders headlessly, and a scripted slider drag changes the value
  as specified in section 6.

### Phase 3: panel

- Swap the `xdg_toplevel` for a layer-shell surface. The drawing, input and timer code stays
  the same.
- Add `anchor`, `margin` and `reserve_space` to the config, and apply them as the surface's
  anchor, margin and exclusive zone.
- If layer-shell is missing, print "compositor doesn't support wlr-layer-shell" and exit nonzero.
- Two `wl_shm` buffers, reused on release. Frame callbacks instead of drawing straight away.
- Fractional scale: done in phase 1. Check it again on the layer surface.
- Outputs (question 9).
- Changing the surface size at run time, for the drawer (question 12).
- Done when: north star stage 1. The clock pill runs top-right under Hyprland next to Waybar,
  with the battery fill, and looks as crisp as the Waybar one. Also a plain clock bar that
  reserves its edge.

### Phase 4: examples and agent docs

- `clock-pill`: north star stage 2, the pill with its full drawer. It can be longer than
  100 lines; it's the real-world test, not a starter example.
- Examples, each under 100 lines: clock (bar with a clock), volume (slider bound to a value,
  without a real audio backend), toggle-row (a few toggles and buttons), and OSD (a centred
  popup that closes itself after a timer).
- Logging call.
- `AGENTS.md` (or `docs/AGENT.md`): the API, the rules (including section 2), the examples, the
  immediate-mode quirks, and the headless workflow.
- Done when: an agent given only the reference document can write a new panel that compiles and
  renders headlessly, in one attempt, in a test run.

### Phase 5: hardening

- Fuzz the headless event parser and the font loader, as mib does.
- Measure binary size, idle memory, and frame time. Record the baseline in the repo.
- Check behaviour when the compositor closes the surface, when the output changes, and when
  the seat disappears.

## 9. Testing

- Phase 0: manual check on Hyprland, plus `make check`.
- From phase 1: unit tests for canvas, font, and UI logic, in C, run by `make test`, with
  sanitisers.
- Golden PNGs for visual regressions. A change to a golden image has to be reviewed.
- From phase 2: headless scripted sessions as integration tests.
- A manual Hyprland check for each Wayland phase, since headless tests can't see the compositor.

## 10. Open questions

Each question is listed with the phase that needs the answer.

| # | Question | Needed by |
|---|---|---|
| 1 | **Name.** Committed as swan for now. "blink" was floated; it collides with Chromium's Blink engine and the blink(1) USB light, and the example would need renaming. Decide together with question 14. | Before sharing |
| 2 | **`swan_box`.** Removed. Blink draws its lights with `swan_space` and `swan_fill`. | Done |
| 3 | **App-chosen fonts.** Decided: build time, not a run-time path. Later: a tool that turns an app's TTF into C data (mib's `subset-font.py` plus `embed-font.py`), an opaque `struct swan_font` and a `font` config field. Needs per-character widths for proportional fonts, and a way for the app to add characters (such as the pill's battery icons). | Phase 4 |
| 4 | **Widget identity.** Scoped call sites and optional `swan_key` blocks. | Resolved |
| 5 | **Headless runs.** Does an app's own binary render headlessly through an environment variable (such as `SWAN_HEADLESS=dir`), or through a separate test API? | Phase 2 |
| 6 | **Hysteresis numbers.** Confirm or change the 4 px dead zone and 33 ms rate limit after the first slider test. | Phase 2 |
| 7 | **Spacer.** Add a flexible spacer widget, so a bar can have left, centre and right groups? | Phase 3 |
| 8 | **Keyboard.** Regular windows support single-line fields. Decide how future layer surfaces request focus. | Partial |
| 9 | **Outputs.** One surface per monitor, one output picked by name, or the compositor's choice? One panel per process either way. | Phase 3 |
| 10 | **Code shared with mib.** Decided: copy. `src/tiny-font.c` is mib's with two changes (font data passed in; `calloc`/`free`), and keeps mib's formatting so the two stay easy to compare. | Done |
| 11 | **Custom looks.** Decided: both. swan ships ready-made components (`swan_battery`, `swan_graph`, `swan_waveform`) and exposes the building blocks they're made from: `swan_space`, `swan_fill` (with corner radius), `swan_clip_begin`/`swan_clip_end`, `swan_text`, `swan_text_width`, `swan_text_height`, `swan_custom`, `swan_canvas_fill`. Shipped components live in `components/` and are compiled with only `include/` visible, so they can't use anything an app couldn't. Apps never get raw pixels. Still open: clicks and hover for custom components (`swan_clicked(ui, rect)` or similar). | Done |
| 12 | **Drawer.** Show the menu by growing the panel's surface on hover and shrinking it on leave, as Waybar does, so no `xdg_popup` is needed. That needs hover state for the whole panel and a call to change size, and the input region must match what is drawn. | Phase 3 |
| 13 | **Slow work and commands.** `draw` runs on every hover and click, so reading status (for example `pgrep hyprsunset`) or running commands there would stall the panel. Status reading now belongs in `poll`, which runs on a schedule, not on every hover. Still open: running commands from a click without blocking (leave `fork`/`exec` to the app, or add a small `swan_spawn`?), separate intervals for cheap and expensive reads, and how a change made elsewhere (a keybinding toggles night light) reaches the panel sooner than the next poll. | Phase 4 |
| 14 | **Prefix.** Done (2026-11-26): every public name is `swan_`, so `ui_label` is `swan_label` and `struct ui` is `struct swan_ui`. | Done |
| 15 | **Linking.** Apps link `libswan.a` statically; `libwayland-client`, `libxkbcommon` and glibc stay dynamic. A fully static binary would need a self-built static libwayland and musl. Fine as is for panels on the same machine. | Later, if needed |

## 11. Risks

- **Scope creep.** Services and popups are the parts people will ask for first. Keep them out
  of v1 and write them down as later work.
- **Immediate-mode quirks.** The one-frame lag and the layout-from-last-frame rule can confuse
  agents. Put them in the reference document early.
- **Font licence and size.** Embedded fonts add size and need a licence that allows embedding.
  Record each font's licence next to it, and check it in the font build step.
- **Compositor coverage.** Only Hyprland is tested in v1. Be explicit about that in the README.
- **Agent-written C.** Memory bugs are the main risk. Sanitisers, fuzzing, and the fixed-bounds
  style from mib's font code help. Consider whether a memory-safe language would suit
  agent-written panels better; that was a deliberate choice for C and is worth revisiting if the
  first panels show problems.

## 12. Next steps

1. **Write small apps** (see "Pick up here"). Fill in the friction log. This decides what comes
   next more than the phase list does.
2. **The clock pill on screen** (north star stage 1), if the apps don't suggest something more
   urgent:
   - A background colour in the config, transparent for the pill.
   - Layer-shell: copy `wlr-layer-shell-unstable-v1.xml` into `protocol/` (it isn't in
     `wayland-protocols`), add `anchor`, `margin` and `reserve_space`, and use a layer surface
     when `anchor` is set, keeping the regular window for testing.
   - `examples/clock-pill.c`: the pill alone, top-right with Waybar's margins, next to Waybar.
     Check position at 1.5x, translucency, and whether Hyprland layer rules (blur, shadow)
     apply to the new namespace.
3. **Input for custom components:** `swan_clicked(ui, rect)` and `swan_hovered(ui, rect)`. The pill
   needs a click (calendar) and hover (drawer).
4. **Then phase 2** (toggle, slider, headless backend) or the drawer (question 12), whichever
   the apps and the pill push towards.
5. **Settle the name and prefix** (questions 1 and 14) before showing swan to anyone else.

Housekeeping:

- `.clang-format` comes from mib, which took it from the Linux kernel (GPL-2.0 header). It's a
  tool config, not code, but worth a look before publishing under MIT.
- The `~/dev` directory is itself an empty git repository that now sees `scratch/swan` as a
  nested repository.
