# AGENTS.md

swan is a small C11 library for Wayland panels. `README.md` covers usage and the swan command.

## Layout

- `include/`: the public API. `swan.h` (`sw_ui` is opaque) and `swan-icons.h`. `swan-host.h` isn't for apps: it has
  what only the host of `swan run --watch` calls. `swan-system.h` is there for older apps, and only includes `swan.h`.
- `src/core/`: the library's core. All of `src/` is built into `.build/libswan.a`, for the tests and examples here.
  `src/swan-all.c` includes all of it, and is compiled as the `swan.o` that people get. `make check` fails if it lacks a source.
  `swan.c` is the window, input and frames; `io.c` is the event loop, on io_uring; `task.c` is `sw_task`, work in
  an I/O scope of its own; `work.c` runs functions on threads of their own, for `sw_io_thread`; `task-thread.c` makes a
  task of one such function, with a copy of its state; `channel.c` is a queue between two threads, which `channel-io.c` empties from the loop; `keep.c` saves settings; `compose.c` makes letters of several keys, such as dead keys; `ui.c` builds
  the frame tree, `layout.c` does flex layout over a flat node array (no drawing), `themes.c` holds
  the themes, `palette.c` reads and writes Omarchy's `colors.toml`, `system-theme.c` follows the
  desktop's theme, `canvas.c` and
  `tiny-font.c` draw pixels and glyphs, `shot.c` runs an app without a window, for `swan agent`, and `shot-controls.c` tells it what each control is. `surface.c` puts drawings on
  Wayland surfaces of their own, below the window and seen through holes in it; only apps with
  shaders link it. `desktop.c` has the workspaces and the active window's title, for apps that ask.
- `src/system/`: optional Linux metrics under `sw_sys_*`. One public function per source file, so
  archive users only link the readers they call; only the volume's four share one. libpulse and
  libsystemd are loaded with `dlopen` when first used, so no app has to link them.
- `src/components/`: the shipped controls and drawings, such as `sw_btn` and `sw_graph`.
  Built with only `include/` visible, like an app. If a control needs something new, make it
  public in `swan.h`, so that an app's own controls can have it too. Labels, divs and text fields
  are in `src/core/`.
- `examples/`: a swan project of teaching UIs, one `.c` file each, built by the CLI against this
  checkout (`.swan-local` points at `..`). List them in `EXAMPLES` in the Makefile. Only
  `CLI_EXAMPLES` ship with the CLI.
- `showcase/`: larger standalone apps, listed in `SHOWCASE`.
- `cli/`: the `swan` command, in C; `cli.h` says what each file is for. It uses libc and
  `third_party/liburing`, nothing else. `cli/swan` is a small script for this checkout: it compiles the command
  with `build.sh` when a source has changed, and runs it. Releases have static ones for x86_64 and aarch64.
  `swan run --watch` builds without sanitizers, to be fast; `library.c` tells whether the
  compiled library fits the computer, and links the host for `--watch`, as part of the install. `cli/templates/AGENTS.md` is the guide that
  `swan init` gives app folders. It is read in every session, so keep it to what an agent wouldn't look up with
  `swan agent docs`, which `docs.c` makes from the comments in the public headers. `tools/agents-guide.py`
  generates the folder and `--project` versions.
- `cli/templates/shaders.py` turns each `SW_SHADER` block into C with slangc, and
  `shader-runtime.c` and `shader-present.h` run it with Vulkan. They are built into the apps that
  use them, never into `libswan.a`. `gpu.mk` does the same for `--project` folders.
- `tests/`: text, canvas, theme and UI tests, plus `shot-test.c`, `system-test.c` and the CLI shell
  tests. Golden images are in `tests/golden/`. `tests/fuzz/` has the programs for `make fuzz`, which GitHub runs each
  night. A picture that it broke goes in `tests/broken/` with the fix, and `img-test` draws it from then on.
  Don't put pictures from icon themes in either: they have licences of their own.
- `verify/`: proofs about small parts of the C, for `make verify`, which needs CBMC. `README.md` there says what
  they cover. Nothing else uses it, and apps never get it. If you change what one is about, run it again.
- `tools/amalgamate.py`: makes one `swan.c` of what `swan-all.c` includes, for `swan init --project` and as a download.
  It relies on clang-format's layout: file-scope declarations start in column 0. It has to compile with a plain `cc -c`.
- `tools/package-release.sh`: the release archive for one kind of processor. `.github/workflows/release.yml` makes them on Ubuntu
  22.04, whose glibc is the oldest that the library fits, and installs them on other distributions with `tests/released.sh`.
- `third_party/wayland/`: the protocols, and Wayland's own, so that Swan compiles where the system's are older.
- `fonts/`, `tools/embed-font.py`: the built-in font, compiled in as C data. `tools/subset-font.py`
  makes it, and says what is in it.
- `include/swan-icons.h`: the Lucide icons, made by `tools/make-icons.py`. `src/core/path.c` draws them.
- `src/core/img.c`: `sw_img`: which pictures are kept, and the thread that reads them. `src/core/picture.c`
  decodes and scales them, with `third_party/stb`, and `src/core/svg.c` draws SVGs. Both must stand any file.
  Only apps that call `sw_img` have them; `tests/components-link.sh` checks that. `README.swan.md` in `third_party/stb` lists our change to it.

## Commands

```sh
make               # library and compile_commands.json
make test          # all tests, with ASan/UBSan and golden images
make check         # exports match the public headers; swan-all.c has every source; swan.c compiles by itself
make examples      # builds each example with cli/swan
make showcase      # builds the showcase apps, skipping those whose libraries are missing
make test-shaders test-presentation  # if you touched shaders; needs slangc, Vulkan and sway
make wayland-desktop wayland-copy  # if you touched workspaces or the clipboard; needs sway
make wayland-transparent  # if you touched transparent windows; needs sway
make wayland-img   # if you touched pictures or surfaces; needs sway and grim
make wayland-tasks # if you touched sw_task, sw_io or sw_s.debounce; needs sway
make wayland-dock  # if you touched sw_dock or opening windows; needs sway and grim
make wayland-max-size  # if you touched max_width or window sizes; needs slangc, Vulkan and sway
make fuzz          # if you touched pictures, settings files, themes in files or pasting; needs clang. FUZZ=svg FUZZ_TIME=300
make verify        # if you touched canvas_bounds or canvas_rect; needs CBMC
make test-volume   # if you touched the volume; needs pipewire-pulse and bwrap
make book          # the book, as .build/book.pdf; needs typst
make format        # clang-format (make format-check only reports)
make ci            # what GitHub runs, for the last commit, on its Ubuntu; needs podman or docker
make golden        # rewrite golden images, only after a deliberate visual change
cd examples && ../cli/swan agent check search --type cal --expect button:Calgary  # or inspect, to list what is shown
cd examples && ../cli/swan agent docs input  # the reference, from the headers' comments
cd examples && ../cli/swan agent shot blink  # writes blink.png without Wayland; see --help for sizes and input
cd examples && ../cli/swan run blink   # SWAN_DEBUG=1 logs each frame
```

Before calling a change done, run `make test && make check && make examples && make format-check`. The build
uses `-Werror`. For a commit made directly on `main`, also run `make ci` (a pull request gets the same
checks from GitHub): it takes its steps from
`.github/workflows/ci.yml`, in a fresh checkout without tags, with an older compiler and older libraries
than here. If it says that it doesn't know something in the workflow, teach `tools/ci.py` about it.

## Rules

- **Layout is Tailwind-flavoured, colour is DaisyUI-flavoured.** There is one container, a block:
  `sw_div(ui, ...) { }`. It stacks its children; `sw_s.flex_row` and `sw_s.grid_cols(n)` change
  that. Before leaving a block early with `return`, `break` or `goto`, call `sw_div_end`, or the
  close is skipped. Styles are members of `sw_s`, and a name means what it means in Tailwind.
  w, h, p, px, py and gap use Tailwind 4 units (4 logical px each); append `_px` for pixels.
  Containers default to an 8 px gap and items stretch, as with `items-stretch`. Add
  `sw_s.items.center` to rows that mix labels, buttons and icons. Colours are theme roles
  (`sw_s.bg.primary`, `sw_c.primary`), never hex. Text picks the `_content` colour of the
  background it sits on. Choose layouts by window width with `sw_sm(ui)` and its siblings.
- **Everything public is `sw_`**, controls and components alike, with DaisyUI's name if it has one.
  A component costs nothing in an app that doesn't call it, and `make check` tests that, so there can be many.
- C names use `sw_` and `SW_`. Swan Sys, the Linux readers, has `sw_sys_`.
  Environment variables, build flags and headers keep the full name.
- Add to the core vocabulary only when an app needs it and can't be written well without it.
- **Keep the library and the apps separate.** Apps include `swan.h` (and optionally
  `swan-icons.h`) and link `libswan.a`. Don't put app-specific sizes, colours or behaviour in
  `src/`. If an app needs something swan can't do, add a public `sw_*` call. Don't work around
  it with a special case.
- **The comments in the public headers are the reference**: `swan agent docs` prints them, and agents read that
  instead of the headers. They are in Doxygen's style:
  - Each function, macro and type that apps use has a comment of its own right above it, `/** ... */`. After a
    field it is `/**< ... */`. In `sw_s`, a comment is for the members below it, up to an empty line or the next one.
  - The first sentence is all that a topic's list shows, so it has to make sense alone. Say what the call is for in
    the words that someone would search for. Not "The same, backwards".
  - No `@param` or `@return`: say it in the text, with an example in C if it helps, indented by 4 more, with an
    empty line before it.
  - Topics are groups: `/** @defgroup input Text fields, ...`, up to `/** @} */`. `@addtogroup` adds to one from
    elsewhere. Put a call in the topic where an app would look for it, and make a new topic only for several.
  - What apps don't call goes between `/** @cond */` and `/** @endcond */`, with plain comments.
  - `make check` tests most of this. Look at the result too: `cd examples && ../cli/swan agent docs input`.
- Internal functions are `static` or use the `sw__` prefix, and never appear in `swan.h`.
- `draw` only shows state. Reading the system belongs in the callbacks that `start` sets up, and
  motion the app works out in `step`. Shaders that use `f.time` move by themselves.
- `third_party/liburing` is vendored. `README.swan.md` there lists our changes; don't make others.
- `make format` lays out the C. It can't do these: a designated initialiser that takes more than one
  line ends with a comma, so each field gets its own (not one inside another: clang-format then
  leaves it alone); an empty `sw_div` has `{ }`, not `;`; and a chain of `? :` that drifts to the
  right becomes an `if`. Put `/* clang-format off */` and `on`, with nothing else in the comment,
  around shaders. The book's `docs/tutorial/steps/` are wrapped by hand.
- The book's PDF isn't in git: GitHub builds it from `docs/` and publishes it when that lands on main. Its
  screenshots are, so if a change alters one, run `python3 docs/figures.py NAME` and commit it.
- Keep release binaries small. Check the size of anything that adds weight; the README gives the
  expected size of an optimised example.

## Git workflow
- This is a small, single developer project in the early stages. `~/dev/swan` holds five permanent
  worktrees of one repository: `main`, and `1` to `4`. Work in the one you were started in, and
  don't remove them.
- Small changes are committed directly to main, in `~/dev/swan/main`. When several agents are
  running, use a numbered folder even for these: agents in `main` would share uncommitted files.
- Larger or parallel work gets a named branch in one of `1` to `4`. A folder is free when `git status`
  is clean and `git branch --show-current` prints nothing; if it isn't free, ask. Then run
  `git switch -c <name> main`, naming the branch after the plan if there is one.
- To open a pull request, when asked:
  1. `git rebase main`. If that brought in new commits, build and test again.
  2. `git push -u origin HEAD`, then `gh pr create`, with a title and body that say what changed and why.
  3. `gh pr checks --watch`. If it says that no checks are reported, CI hasn't started: try again shortly.
     Fix failures with new commits on the branch.
- To land it, only when the user explicitly says to merge:
  1. `gh pr checks --watch && gh pr merge --merge`. Don't use `--squash` or `--rebase`, which replace the
     commits, or `--delete-branch`, which tries to switch to main here. GitHub deletes its copy of the branch.
  2. `git -C ../main pull --ff-only --prune`. If it refuses, main has commits that aren't pushed: ask.
  3. `git switch --detach main && git branch -d <name>`. A branch that still exists is unfinished work.
- Branches named `keep-*` are the exception: they are kept on purpose, so never delete them, even if
  they are merged.
- Plans (`swan-plan-*.md`) are gitignored, so never commit them. They are mostly written in `main`,
  then moved to the folder that will implement them.
- Never re-write the history of main. A `reference-transaction` hook in `~/dev/swan/.git/hooks` refuses
  it; don't work around the hook.
- Never push to main, or push tags: allow the user to do that. Push a feature branch only when asked for a pull
  request, or to update one that is open. Never force push, except `--force-with-lease` to your own pull
  request's branch after a rebase.
