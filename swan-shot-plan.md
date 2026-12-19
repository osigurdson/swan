# swan: screenshots and fitted windows plan

Status (2026-12-19): implemented in 0.2.0. The proposal below records the original design.
`swan shot NAME` writes `NAME.png` by default and accepts `-o FILE.png`. The
headless test decodes the PNG and compares every pixel with `ui_render`.
Both agent guides have been checked with fresh projects. The monitor was
inspected manually. A timed fresh-agent trial remains open.

Motivation. Two changes that came out of timing coding agents building a
system monitor panel (about 65 s to a clean build, twice). Both runs worked, and both agents said
the same thing: they couldn't see what they'd made. They guessed the window size, worried about
clipping, and couldn't check whether a title and a value lined up.

## 1. Screenshots: `SWAN_SHOT`

An app run with `SWAN_SHOT=out.png` doesn't open a window. It runs `poll` once, draws one frame
headless at its window size, writes the PNG and exits. An agent can then look at the image,
since agents read PNG, and fix the layout before handing over.

```sh
SWAN_SHOT=shot.png ./sysmon     # a --project, after make
swan shot sysmon                # a swan folder: builds, then the same
```

**In the library, not the CLI.** The pixels have to come from swan's renderer anyway, and swan
already draws whole apps headless for its tests (`ui_init` and `ui_render` in `tests/ui-test.c`).
Putting it in `swan_run` means:

- It works with `make` and any build, with no swan command at all: a `--project` guide just says
  `SWAN_SHOT=shot.png ./NAME`.
- `swan shot NAME` stays a few lines of shell: build like `swan build`, run with the variable.
  The CLI doesn't grow much, so this doesn't force the C port.

**Details to settle:**

- **PNG writer.** Uncompressed PNG (stored deflate blocks, CRC and Adler checksums) is about 80
  lines and needs no zlib. It's code in every app, a few KB; gc-sections can't drop it, because
  `swan_run` refers to it. Measure; if it matters, put it behind a weak symbol or accept it.
- **Size and scale.** The window size from `struct swan_app` (or the fitted size, section 2), at
  scale 1 by default. `SWAN_SHOT_SCALE=2` for a HiDPI look, so agents see what most laptops show.
- **State.** One `poll` before the frame, as a real start does. Graphs fed by history are empty
  after one poll; `SWAN_SHOT_POLLS=n` could run more, with no sleep between them.
- **Theme.** `SWAN_THEME` already works, so `SWAN_THEME=light SWAN_SHOT=...` shows another theme.
- **No Wayland needed,** so it also works over SSH and in CI. Could later back golden-image tests
  of apps.
- **Guides.** Both `AGENTS.md` versions get one line: check the layout with a screenshot before
  finishing.

## 2. Windows that fit their content

Today a window with no `width` and `height` is 400 × 300, so an agent has to guess a size from
layout code it can't see. Instead, 0 means **fit the content**: lay out once at the natural size
before the first configure, and ask for that size. A given `width` or `height` still wins, and
either can be given alone (a 320 px wide panel as tall as its content).

- Tiling compositors pick the size themselves, as now.
- When the content grows later (a battery appears), keep the size: windows that resize on their
  own are annoying. Possibly an opt-in later.
- Text input and empty states: a natural size with an empty list may be tiny. Keep a minimum,
  or document that apps with changing content should give a size.
- The docs for `width` and `height` in `swan.h` change, and `SWAN_SHOT` uses the fitted size.

## 3. Order

1. Fitted windows: small, and `SWAN_SHOT` depends on knowing the size.
2. `SWAN_SHOT` in the library, with a test that compares a shot with `ui_render`'s pixels.
3. `swan shot` in the CLI, and the guide line.
4. Rerun the sysmon trial and see whether the agent uses it, and how long it adds.
