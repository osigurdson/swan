# swan: plan

Status (2026-11-24): phases 0 and 1 are built (section 8): a regular window with labels,
buttons, a shipped battery component and the building blocks for custom components, text in
the built-in font, fractional scaling, `poll` for reading the system, and `make test` with
golden images. Two commits on `main`. The clock pill exists as a custom component in
`examples/battery.c`; it still needs a layer surface to sit on the screen edge.

## Pick up here: write small apps and see how it feels

The next session's focus is using swan, not extending it: write a few small apps, notice what
is awkward, and let that decide what to build next. Keep the library/app rule (section 2): if
an app needs something swan can't do, write it down rather than working around it in `src/`.

### Getting going

```sh
cd ~/dev/scratch/swan
make                       # library, compile_commands.json
cd examples && swan run battery --watch   # or blink, cpu
SWAN_DEBUG=1 swan run      # log every frame and what caused it
make test && make check    # tests (sanitisers, golden images) and the export check
make examples-release      # each example optimised and stripped, as examples/NAME
```

A new app: `swan new NAME` in `examples/` (or `--example battery` to start from one) and add
`NAME` to `EXAMPLES` in the Makefile. Outside the repo: `swan init myapp --link ~/dev/scratch/swan`.
Hyprland tiles new windows; float one with `windowrule = float, class:^(NAME)$`.

What an app has to work with today (`include/swan.h`, about 15 calls):

- `swan_run(&app)` with `draw`, and optionally `name`, `width`, `height` (400 x 300), `state`, `poll`
  and `poll_ms`. `poll` reads the system and returns true on change; `draw` only shows state.
- Layout: widgets stack vertically; `swan_row_begin`/`swan_row_end` puts them side by side.
- Widgets: `swan_label`, `swan_button` (returns true when clicked), `swan_box`, `swan_battery`.
- Own components: `swan_space`, `swan_fill` (corner radius), `swan_clip_begin`/`swan_clip_end`,
  `swan_text`, `swan_text_width`, `swan_text_height`, and `SWAN_ROW_HEIGHT` for lining up with rows.

### Small apps to try

Each fits what swan can do today and should run into at least one gap:

| App | Exercises | Likely to hit |
|---|---|---|
| Clock and date | `poll` once a second, labels | No text sizes: a big clock face isn't possible |
| System monitor: add memory from `/proc/meminfo` to `examples/cpu.c` | `poll` keeping deltas, custom bar components | Label colours are fixed; no right-alignment |
| Pomodoro timer: start, pause, reset, countdown | Button state, a custom progress ring or bar | Clicks on custom components |
| Toggles: night light, brown noise | Buttons that run commands | Running a command blocks the panel (question 13); no toggle widget |
| Volume: `wpctl get-volume` in `poll`, + and - buttons | Reading slow commands | No slider; `popen` in `poll` blocks |

Performance, measured: a busy frame (15 clipped rounded pills and text at 1.5x) takes about
1.3 ms to draw, so 10 Hz data costs around 1% of a core. `examples/cpu.c` samples at 10 Hz and
uses under 0.1% of a core and about 10 MB resident. If it's ever needed: rounded fills compute a
square root for every pixel (only the corners need it), and every frame redraws and re-uploads
the whole window. Data pushed from a socket or pipe needs fd watching (question 13); `poll`
only samples on a timer.

### Gaps you will probably hit

Known now, not yet built. If one gets in the way, note it in the friction log below:

- **Text:** one size (14 px), one monospace font, one colour for labels. Workaround: `swan_text`
  in a `swan_space` takes a colour. Characters outside the 134 in the subset draw as a box (no
  battery or bolt icons yet; question 3).
- **Input:** custom components can't take clicks or hover (`swan_clicked(ui, rect)` is the
  likely shape). No toggle or slider (phase 2). No keyboard.
- **Layout:** rows and vertical stacking only. No spacer, alignment or columns (question 7).
  The window size is fixed by the app; layout doesn't adapt to the size Hyprland gives it.
- **Window:** a regular, tiled window with a fixed dark background. No transparency and no
  screen-edge placement until layer-shell (phase 3).
- **Commands:** `system`/`popen` in `poll` or a click blocks the event loop while it runs.
- **Identity:** widgets are told apart by call order, so showing a widget only sometimes
  shifts the ones after it. Harmless unless a click lands mid-change.

### Friction log

Add a line per awkward moment while writing apps: what you tried, what got in the way, and the
workaround. This list decides the next phase.

- (empty)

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
- No text input.
- No Windows, macOS, or X11. Wayland only.
- No GPU rendering. Drawing is CPU, into shared memory.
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
- `make check` fails if `libswan.a` exports any symbol not named `swan_*`. Internal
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
| Widgets | Widgets: label, box, button, and shipped components (battery). Building blocks for your own: space, fill, clip, text. Toggle and slider in phase 2. |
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
	const char *name;                    /* window title and app id; "swan" if NULL */
	int width, height;                   /* logical pixels; 0 means 400 x 300 */
	void *state;                         /* may be NULL */
	void (*draw)(struct swan_ui *ui, void *state);    /* required: shows the state */
	bool (*poll)(void *state);           /* optional: reads the system, true on change */
	int poll_ms;
};
int swan_run(const struct swan_app *app);

void swan_row_begin(struct swan_ui *ui);
void swan_row_end(struct swan_ui *ui);

void swan_label(struct swan_ui *ui, const char *text);
void swan_box(struct swan_ui *ui, uint32_t argb);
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
- `xkbcommon` only if keyboard input stays in v1 (question 8).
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
| `swan_box` | Output: the app chooses what is drawn, and the library draws it. |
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
		swan_box(ui, b->on && b->lit == i ? 0xffffcc00 : 0xff333338);
	if (swan_button(ui, "Toggle"))
		b->on = !b->on;
	swan_row_end(ui);
}

/* main: .width = 400, .height = 80, .draw = draw, .poll = poll, .poll_ms = 100 */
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

- Widget identity across frames (question 4), then `swan_toggle`, `swan_slider` and `swan_close`.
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
- Keyboard (question 8) and outputs (question 9).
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
- A `swan new NAME` command that writes a working skeleton.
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
| 2 | **`swan_box`.** Kept for now (status dots, lights). May be redundant now that `swan_space` plus `swan_fill` can draw the same thing; drop it if no app uses it. | Phase 4 |
| 3 | **App-chosen fonts.** Decided: build time, not a run-time path. Later: a tool that turns an app's TTF into C data (mib's `subset-font.py` plus `embed-font.py`), an opaque `struct swan_font` and a `font` config field. Needs per-character widths for proportional fonts, and a way for the app to add characters (such as the pill's battery icons). | Phase 4 |
| 4 | **Widget identity.** How does a widget keep its identity across frames? Sliders need it while dragging, and two buttons with the same label would collide. | Phase 2 |
| 5 | **Headless runs.** Does an app's own binary render headlessly through an environment variable (such as `SWAN_HEADLESS=dir`), or through a separate test API? | Phase 2 |
| 6 | **Hysteresis numbers.** Confirm or change the 4 px dead zone and 33 ms rate limit after the first slider test. | Phase 2 |
| 7 | **Spacer.** Add a flexible spacer widget, so a bar can have left, centre and right groups? | Phase 3 |
| 8 | **Keyboard.** Leave keyboard input out of v1? A layer surface with keyboard focus takes typing away from other windows. | Phase 3 |
| 9 | **Outputs.** One surface per monitor, one output picked by name, or the compositor's choice? One panel per process either way. | Phase 3 |
| 10 | **Code shared with mib.** Decided: copy. `src/tiny-font.c` is mib's with two changes (font data passed in; `calloc`/`free`), and keeps mib's formatting so the two stay easy to compare. | Done |
| 11 | **Custom looks.** Decided: both. swan ships ready-made components (`swan_battery` so far) and exposes the building blocks they're made from: `swan_space`, `swan_fill` (with corner radius), `swan_clip_begin`/`swan_clip_end`, `swan_text`, `swan_text_width`, `swan_text_height`. Shipped components live in `components/` and are compiled with only `include/` visible, so they can't use anything an app couldn't. Apps never get raw pixels. Still open: clicks and hover for custom components (`swan_clicked(ui, rect)` or similar). | Done |
| 12 | **Drawer.** Show the menu by growing the panel's surface on hover and shrinking it on leave, as Waybar does, so no `xdg_popup` is needed. That needs hover state for the whole panel and a call to change size, and the input region must match what is drawn. | Phase 3 |
| 13 | **Slow work and commands.** `draw` runs on every hover and click, so reading status (for example `pgrep hyprsunset`) or running commands there would stall the panel. Status reading now belongs in `poll`, which runs on a schedule, not on every hover. Still open: running commands from a click without blocking (leave `fork`/`exec` to the app, or add a small `swan_spawn`?), separate intervals for cheap and expensive reads, and how a change made elsewhere (a keybinding toggles night light) reaches the panel sooner than the next poll. | Phase 4 |
| 14 | **Prefix.** Done (2026-11-26): every public name is `swan_`, so `ui_label` is `swan_label` and `struct ui` is `struct swan_ui`. | Done |
| 15 | **Linking.** Apps link `libswan.a` statically; `libwayland-client` and glibc stay dynamic. A fully static binary would need a self-built static libwayland and musl. Fine as is for panels on the same machine. | Later, if needed |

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
