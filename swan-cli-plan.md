# swan: CLI plan

Status (2026-12-19): `make install` is built. As a normal user it installs the swan command
into `~/.local/bin` and this version into `~/.local/share/swan/<version>/` (root: `/usr/local`;
packagers: `PREFIX`, `DESTDIR`). A version is installed as source, the same layout as `make
dist`: `swan.h`, `swan.c` (the whole library in one generated file, as SQLite ships `sqlite3.c`,
with the protocol code, the font and the licences), starters and examples. The CLI compiles
`swan.c` on first use into `~/.cache/swan/<version>/`, and resolves `.swan-version` as
semver (a pin accepts later versions in its series). `make install` replaces the version in
its series and that version's cache, and adds a new series alongside; a pin nothing installed
accepts falls back to the newest installed version with a warning. `make uninstall` removes
every version and the cache. The
CLI's version is written in by `make install` from the Makefile's `SWAN_VERSION` (a copy run
from the repo says `dev`); git tags as the source of the version are planned. `swan init` works without `--link`: it pins the newest installed version and names the
starter after the folder. `swan run` and `swan build` outside a project point to `swan init`,
and `--link` is for working on swan itself. Tested with an empty `HOME`: install, init, a clean
`clangd --check`, build, `--project` and `make`, uninstall. Still to do, and where this document
is out of date: the CLI becomes a C program, releases are a tarball of `make install` built on
an old glibc (ubuntu:22.04) and unpacked by `install.sh`. `swan.pc` and prebuilt release
libraries are gone. Sections 2–5 and 7 below predate this: where they say `libswan.a` or
`swan.pc`, read `swan.c`.

Earlier status (2026-11-25): steps 1–3 of section 7 are built: `make dist`, the removal check
(`make check`), and `cli/swan` with `init`, `run` (and `--watch`), `build`, `install`, `link`,
`unlink`, `doctor`, `path` and `version`, using a local checkout only. Since 2026-11-26 a project is a
folder of UIs, one `.c` file each (`swan run bar`, `swan run battery`), with `swan new NAME` to add
one; `swan build` with no name builds them all. The repo's `examples/` is such a project, with a
committed `.swan-local` holding `..` (a relative path is relative to the project). Where the build
differs from the design below, the design has been updated. This is the plan for `swan`, an optional
command-line tool that takes someone from nothing to a running panel without writing a Makefile.
The library plan is `swan-plan.md`.

## 1. Who it's for, and why

The target user is someone building a bar or widgets with Quickshell today. They're at home in
config files and the terminal, often on Arch or NixOS, use Hyprland or Niri, and share their
setup through a dotfiles repo. Many aren't C programmers and don't know Make. They expect to
edit a file, save, and see the change.

What using swan from outside this repo is like today (tried 2026-11-25 with a fresh clone and an
app in a separate folder):

- Building swan itself works: `make` in a fresh clone succeeds.
- Linking an app is guesswork. `cc -I../swan/include main.c ../swan/.build/libswan.a` fails with
  undefined `wl_proxy_*` errors that never mention swan; you have to work out that
  `-lwayland-client` is missing. The README doesn't say how to build an app outside the repo.
- Argument order matters: putting `libswan.a` before `main.c` gives undefined `swan_*` errors.
- No release path for apps: `make release` builds only the bundled examples, so the small
  stripped binary means copying flags out of the Makefile.
- Building from source needs `wayland-scanner`, `wayland-protocols` and Python, on top of `cc`.

The CLI is optional. A C programmer can always use `swan.pc` (section 4) in their own Makefile.

## 2. The flow

```sh
curl -fsSL https://…/install.sh | sh    # puts swan in ~/.local/bin
swan init .                             # writes bar.c, pins the library, fetches it
swan run bar.c --watch                  # edit, save, see it
swan install                            # ~/.local/bin/mybar
```

Only `cc` and `libwayland-client` are needed on the user's machine. The library comes prebuilt
from a GitHub release.

## 3. Commands

### Install (`install.sh`)

- Downloads the `swan` script (POSIX shell) into `~/.local/bin` and checks its checksum.
- Checks that `~/.local/bin` is on `PATH`, and prints the line to add if not.
- Kept short and readable, since careful users read it before piping it into `sh`.

### `swan init [dir]`

Writes files and pins a version. Like `cargo new` and `uv init`, it doesn't rely on the
network: fetching belongs to "make sure the pinned version is present" (section 4), which
`init` calls only as a convenience.

- Checks for `cc` and `libwayland-client`, and prints the install command for the distro if one
  is missing (e.g. `pacman -S base-devel`). This check is also `swan doctor`.
- Pins the latest release in `.swan-version`, which needs one small request to GitHub for the
  latest tag. Offline, it pins the newest version already downloaded. If none is, it writes the
  files and says to run `swan upgrade` later.
- Copies `bar.c` from the library's `share/swan/templates/`, so the starter code always matches
  the `swan.h` it builds against. `--example cpu` copies an example instead.
- Writes `.gitignore` (`.build/`) and a `.clangd` that points clangd at
  `.build/compile_commands.json`, which `init`, `link`, `run` and `build` keep up to date.
  Without it, the editor reports `swan.h` missing. `.clangd` holds no paths, so it can be
  committed.
- Then fetches the pinned version. If that fails, `init` still succeeds and warns.

### `swan run [file.c...] [--watch]`

With no files, builds every `.c` file in the project's top directory (so a project can be
several files); with files, just those. Fetches the pinned version if missing, builds at
`-O0 -g` with AddressSanitizer and UBSan (`--no-sanitize` turns them off) into `.build/`, and
runs it. Arguments after `--` go to the app. Any
compiler error is reduced to the first error with its line in context. Linker errors become
plain messages ("swan 0.1.0 isn't downloaded", "libwayland-client not found") instead of
`wl_proxy_*` noise.

`--watch` rebuilds and restarts on save, the closest C gets to Quickshell's live reload:

1. Build. Only the app compiles (the library is prebuilt), so a few hundred milliseconds at most.
2. Start the app.
3. Wait for a change to anything in the project: `*.c`, `*.h`, `fonts/`, `.swan-version`.
4. Rebuild. **If the build fails, leave the old app running** and print the error.
5. If it succeeds, stop the old app (SIGTERM, SIGKILL after a short timeout), start the new one,
   and go back to 3.

Details:

- Watch the directory, not the file: Vim and others save by writing a new file and renaming it
  over the old one.
- Debounce: wait about 100 ms after the last event before rebuilding.
- Build before killing, so the gap with nothing on screen is only process startup. Starting the
  new app before stopping the old one would close the gap, but with layer-shell both would
  reserve space and windows would jump twice.
- No crash loop: if the new build crashes at startup, show its output and wait for the next save.
- App output passes through, with a separator on each reload (`── rebuilt in 180ms ──`).
- Uses `inotifywait` (inotify-tools) when installed, otherwise polls the modification times
  every 250 ms, which needs nothing.
- State doesn't survive a reload: each reload is a new process. Bars mostly refill from `poll`
  in the first frame. A save/restore hook can come later if someone asks.

### Other libraries: `swan-pkg:`

A UI that needs a system library names its pkg-config packages in a comment, anywhere in its
source:

```c
/* swan-pkg: libpulse-simple */
```

`run`, `build` and `install` add `pkg-config --cflags --libs` for them, and the editor setup
(`compile_commands.json`) gets the include flags. A missing package is an error naming it. This
keeps one-file UIs one file, with no Makefile, when they reach for audio, D-Bus and so on.

### `swan build [--debug]` and `swan install`

`build` writes the app next to its source (`bar.c` builds `./bar`, added to `.gitignore`).
By default it's optimised: `-O2`, `-Wl,--gc-sections` and `-s`. `--debug` gives the same build
as `run` (`-O0 -g` with sanitizers). `run` and `install` keep their own copies in `.build/`.

`install` makes a release build and copies it into `~/.local/bin`, then prints the line to
start it with the session (e.g. `exec-once = mybar` for Hyprland). It's separate from
`build` (like `cargo build` and `cargo install`) so that building never writes
outside the project. `-o NAME` names the app for both.

### Version commands

- `swan fetch` downloads the pinned version explicitly, e.g. before going offline.
- `swan upgrade` moves `.swan-version` to the latest release and fetches it.
- `swan self-update` updates the CLI.
- `swan doctor` runs the dependency checks from `init`, plus what building a linked checkout
  needs, and prints the distro's install command for what's missing.
- `swan path` prints where the library is (the linked checkout's `.build/dist`, or the pinned
  version), for Makefiles and scripts you write yourself.

### `swan init --project`

Built 2026-12-19. Makes a plain C project that builds with `make` alone, for an app that has
outgrown one file per UI or should ship as an ordinary source tree. It works on a new folder,
and also on an existing folder of UIs, which is how a project outgrows the CLI.

- A new project gets `main.c` with a bare `draw` function, and the app is named after the
  folder: `make` builds `./myapp`, and so do `swan build` and `swan run myapp`, which treat
  `main.c` as the folder's app. The Makefile says so with `myapp_MAIN := main.c`. An existing
  folder keeps its UIs and gets no `main.c`.

- Copies `swan.h` and `swan.c` next to the app, as people vendor SQLite. `swan.c` already
  contains the generated files (Wayland protocol glue, the embedded font), so the project
  doesn't need `wayland-scanner`, `wayland-protocols` or Python, and its internals are static,
  so it needs no `objcopy`. It's source, not a prebuilt archive: it builds on any architecture
  and can be read. Changing it means changing a generated file; changes belong in swan's
  sources.
- Writes a `Makefile` with every UI in `APPS`, using the flags `swan build` uses. It compiles
  `swan.c` once into `.build/swan.o` and links it into each app. `make DEBUG=1` gives the
  sanitizer build. `NAME_SOURCES` adds .c files to an app, and `NAME_PKGS` comes from its
  `swan-pkg:` lines.
- Writes `compile_flags.txt` for clangd, and removes swan's `.clangd` if it's unchanged.
- Runs `git init`, as `cargo new` does, only if git is installed and the folder isn't already
  inside a repository (a dotfiles repo, say). No commit. `--no-git` skips it.
- Keeps what's there, like the rest of `init`: an existing `swan.c`, `swan.h` or `Makefile` is
  left alone. To update the library, delete `swan.c` and `swan.h` and run it again.
- `.swan-version` stays, recording the version `swan.c` came from. `swan run` and `swan build`
  use the project's own `swan.c` (compiled into `.build/swan.o`), so they match `make`, and
  `swan.c` is never mistaken for a UI.

### `swan link <path>` / `swan unlink`

Uses a local swan checkout instead of a downloaded release, for working on swan and an app at
the same time without going through GitHub (like `npm link` or a Cargo `path` dependency).

- `swan link ~/dev/scratch/swan` writes the path to `.swan-local` and adds that file to
  `.gitignore`. `swan unlink` removes it, and the project goes back to its pinned release.
- Linking belongs to the machine, not the project: `.swan-version` is untouched, so a dotfiles
  repo never carries a path into someone's home directory. That's why it's an ignored file and
  not a value in `.swan-version`. An environment variable would be simpler but is easy to forget
  in a new terminal.
- When linked, `run` and `build` first run `make -C <path> dist` (a no-op if swan hasn't
  changed) and use `<path>/.build/dist/` exactly as they'd use a downloaded version.
- `--watch` also watches the checkout's `src/`, `components/` and `include/`, so editing a
  component in swan reloads the app.
- Every run says which library it uses, e.g.
  `using local swan at ~/dev/scratch/swan (4c4c24b, dirty)`.

### `swan font add <font.ttf> --name <name>`

Lets an app use its own font, the same way the built-in one is made (mib's subset and embed).
Writes `fonts/<name>.tvf` into the project (pinned like the library, so it travels with
dotfiles), plus the font's licence. `run` and `build` compile it in automatically.

Which characters go in the subset:

- Default: printable ASCII and Latin-1, for text that comes in at runtime (workspace names, song
  titles).
- Scan the source: add every non-ASCII character in the project's string literals. Pasting a
  Nerd Font icon into `bar.c` then just works.
- `--chars` / `--range` for runtime-only text such as CJK titles.
- `--size`, if TVF stores glyphs at fixed pixel sizes (to check against mib's format).

Each font is one data array, so an app pays for every font it includes, but only for the glyphs
in its subset (32 Nerd Font icons measured at +7 KB).

## 4. Pin, storage and the release tarball

The project holds only `.swan-version` (`0.1.0`) and its own files. Libraries live in
`~/.local/share/swan/<version>/`: shared between projects, and not in `~/.cache`, where cleaners
would delete them. Someone who clones a dotfiles repo with a swan bar runs `swan run bar.c` and
the pinned version is fetched.

Each GitHub release has one tarball per architecture (`x86_64`, `aarch64`) and a `SHA256SUMS`
the CLI checks:

```
swan-0.1.0-x86_64-linux-gnu.tar.gz
└── swan-0.1.0-x86_64-linux-gnu/
    ├── VERSION                  # version, target, git commit
    ├── lib/
    │   ├── libswan.a
    │   └── pkgconfig/swan.pc
    ├── include/
    │   └── swan.h
    ├── share/swan/
    │   ├── templates/bar.c      # what `swan init` writes
    │   └── examples/            # blink.c, battery.c, cpu.c (from examples/NAME/NAME.c)
    └── licenses/
        ├── LICENSE              # swan
        └── OFL.txt              # the embedded JetBrains Mono subset
```

- Not included: protocol headers, `wayland-scanner` output, the font file and Python. They're
  all inside `libswan.a`.
- One `libswan.a` for debug and release, built with `-O2 -g -fPIC -ffunction-sections
  -fdata-sections`. `-g` gives backtraces in `swan run`. The release link drops unused code and
  strips debug info. `-fPIC` lets it link into the PIE executables distro compilers build by
  default.
- Built on an older glibc baseline (e.g. Ubuntu 22.04 runners) so it runs on older systems too.
  musl (Alpine) and other architectures use `swan init --from-source`.
- `VERSION` is `key=value` lines, readable from shell:
  ```
  version=0.1.0
  target=x86_64-linux-gnu
  commit=4c4c24b
  ```
- `swan.pc` uses `${pcfiledir}`, so it works wherever the tarball is unpacked:
  ```
  prefix=${pcfiledir}/../..
  libdir=${prefix}/lib
  includedir=${prefix}/include

  Name: swan
  Description: Small Wayland panels in plain C
  Version: 0.1.0
  Requires: wayland-client
  Cflags: -I${includedir}
  Libs: -L${libdir} -lswan -lm -Wl,--gc-sections
  ```

The tarball is the output of `make dist` in the swan repo (unpacked into `.build/dist/`),
packed up. `swan link` uses that same directory, so day-to-day local use tests the exact layout
users get.

The contract, hard to change once dotfiles depend on it: the directory names (`lib`, `include`,
`share/swan/templates`), the `VERSION` format, and `.swan-version`. Everything inside can change
between releases, and any CLI version should work with any library version.

## 5. Unused components cost nothing

Apps link `libswan.a` statically. `libswan.a` holds one object (made with `ld -r` so internal
symbols can be hidden), so the linker takes all of it, and removing unused code relies on
`--gc-sections`, which needs:

1. The library built with `-ffunction-sections -fdata-sections`, which the tarball's is. The
   repo's normal build (`-O2 -g`) isn't; only `make release` is.
2. The app linked with `-Wl,--gc-sections`: `swan build` passes it, and `swan.pc` has
   it for people with their own Makefile.

Then shipping many components doesn't grow apps that don't use them, as long as components stay
plain functions the app calls directly. A table of components (a registry looked up by name, a
theme listing every draw function) would keep them all. Shared data is all-or-nothing: an app
that draws text includes the whole font.

Add a check alongside `make check`: link the smallest example and confirm no `swan_battery` code
is in it, so a refactor that breaks removal gets caught.

## 6. What the library needs first

- **`make dist`**: builds the release layout (section 4) unpacked into `.build/dist/`, with the
  tarball's flags. Needed before anything else, since `swan link` uses it.
- **Release pipeline**: CI that runs `make dist` on a tag, packs the tarballs and publishes
  `SHA256SUMS`.
- **Public font API**: `swan.h` describes only the built-in font. `tiny_font_open(data, size)`
  isn't public. Something like `swan_font *swan_font_open(const void *data, size_t size)` and a
  way to pick a font per label or per UI, before `swan font add` can do anything.
- **Layer-shell** (phase 3 in `swan-plan.md`): this audience builds bars, which need it.
  Without it Hyprland tiles the window. It matters more than the CLI.

## 7. Order

Local first: everything up to step 3 works without GitHub.

1. `make dist` in the swan repo (with `swan.pc`, `VERSION` and templates), and the removal check.
2. The `swan` script with `swan link`/`unlink`, `init`, `run`, `build` and `doctor`, using the
   linked checkout. Install it by copying it to `~/.local/bin` for now.
3. `swan run --watch`, including watching the linked checkout.
4. Releases: CI that packs `make dist` into tarballs, then `install.sh`, fetching in `init` and
   `run`, `swan fetch`, `swan upgrade` and `swan self-update`.
5. Public font API, then `swan font add` using mib's Python subsetter (requires Python with
   `fontTools`, with a clear message if missing, e.g. `pacman -S python-fonttools`).
6. Later: AUR packages (`swan`, `swan-bin`) and a Nix flake. A converter written in C on
   `stb_truetype` (already in `third_party/`) to drop Python from `swan font`, if it turns out to
   be a barrier.

## 8. Open questions

1. How TVF handles size and fractional scale, and so whether `swan font add` needs `--size`.
2. Font licences: under the OFL a subset counts as a modified font, and fonts with Reserved Font
   Names aren't supposed to keep their name when modified. Work out what `swan font add` should
   say or do about that.
3. The CLI's own versioning, and how `self-update` finds and checks new versions.
