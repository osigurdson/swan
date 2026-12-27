"""Join swan's library into one swan.c, as SQLite ships sqlite3.c.

Usage: amalgamate.py OUTPUT.c VERSION COMMIT --include DIR... --hide OBJECT.o...
       --license FILE... --sources FILE...

The result needs both public headers next to it, libwayland-client and libxkbcommon.
Each source is copied in order and its local headers are inlined the first
time they're included. The library's internal names (every global the objects
define that isn't sw_*, swc_* or swansys_*, from nm) become static, so an app can define its own
ui_init or canvas_fill without a clash, and only sw_*, swc_* and swansys_* leaves swan.c.
"""
import re
import subprocess
import sys
from pathlib import Path


def take(flag):
    """The arguments after flag, up to the next --flag."""
    if flag not in sys.argv:
        return []
    rest = sys.argv[sys.argv.index(flag) + 1:]
    end = next((i for i, a in enumerate(rest) if a.startswith("--")), len(rest))
    return rest[:end]


output, version, commit = Path(sys.argv[1]), sys.argv[2], sys.argv[3]
include_dirs = [Path(d) for d in take("--include")]
licenses = [Path(f) for f in take("--license")]
sources = [Path(f) for f in take("--sources")]

hidden = set()
for obj in take("--hide"):
    for line in subprocess.run(["nm", "-g", "--defined-only", obj], check=True,
                               capture_output=True, text=True).stdout.splitlines():
        parts = line.split()
        if len(parts) == 3 and (
            not parts[2].startswith(("sw_", "swc_", "swansys_"))
            or parts[2].startswith(("sw__", "swansys__"))
        ):
            hidden.add(parts[2])

# Some internals are only there for swan's tests (ui_render) or for protocols
# swan binds without calling (the tablet tables), so unused ones aren't warned.
GNU_C = "".join(f'#pragma GCC diagnostic ignored "-W{w}"\n' for w in
                ("pedantic", "pointer-arith", "sign-compare", "unused-parameter", "unused-function"))
INTERNAL = "static SWAN__INTERNAL "
defined = set()  # hidden names whose definition is already in the output
inlined = set()
out = []


def find_header(name):
    for d in include_dirs:
        if (d / name).is_file():
            return d / name
    return None


def hide(line):
    """Make a file-scope declaration or definition of a hidden name static.

    swan's sources are clang-formatted: file-scope declarations start in
    column 0 with the name before the first ( or =, and indented lines are
    inside a body."""
    if not line.removeprefix("__cold ")[:1].isalpha() or line.startswith(("static ", "typedef ", "return ")):
        return line
    if re.match(r"(struct|enum|union)\s+\w+\s*\{", line):
        return line  # a type, which may share a function's name
    head = re.split(r"[(=]", line, maxsplit=1)[0]
    names = [n for n in re.findall(r"[A-Za-z_]\w*", head) if n in hidden]
    if not names:
        return line
    name = names[-1]
    for word in ("extern ", "WL_PRIVATE "):
        if line.startswith(word):
            # An array of unknown size can't be declared static before its
            # definition, so the definitions come first and it's dropped.
            if word == "extern " and re.search(r"\[\s*\]", head + line) and name in defined:
                return f"/* {line.strip()} (defined above) */\n"
            return INTERNAL + line[len(word):]
    if "=" in line or line.rstrip().endswith(("{", ")")):
        defined.add(name)  # a definition, not a prototype
    return INTERNAL + line


def emit(path):
    for line in path.read_text().splitlines(keepends=True):
        m = re.match(r'\s*#\s*include\s+"([^"]+)"', line)
        if m and m.group(1) not in ("swan.h", "swan-system.h"):
            header = find_header(m.group(1))
            if header is None:  # a system header written with quotes
                out.append(line)
            elif header not in inlined:
                inlined.add(header)
                out.append(f"/* ---- {header.name} ---- */\n")
                # wayland-scanner's headers define a static inline function for
                # every request, used or not; in a .c file clang warns of each.
                # liburing's are the same, and use GNU C.
                vendored = "liburing" in header.parts
                generated = vendored or header.name.endswith("-client-protocol.h")
                if generated:
                    out.append("#pragma GCC diagnostic push\n"
                               '#pragma GCC diagnostic ignored "-Wunused-function"\n')
                if vendored:
                    out.append(GNU_C)
                emit(header)
                if generated:
                    out.append("#pragma GCC diagnostic pop\n")
            continue
        if re.match(r"\s*#\s*define\s+_(GNU|DEFAULT|POSIX_C)_SOURCE\b", line):
            continue  # once, at the top
        out.append(hide(line))
    if not out[-1].endswith("\n"):
        out.append("\n")


preamble = [
    f"/* swan {version} ({commit}): small Wayland panels and apps in plain C.\n",
    " *\n",
    " * This is the whole library in one file, generated from swan's sources by\n",
    " * tools/amalgamate.py. Don't edit it: change the sources and generate it again.\n",
    " * Compile it with your app, with both headers next to it:\n",
    " *\n",
    " *   cc -std=c11 -O2 -ffunction-sections -fdata-sections $(pkg-config --cflags wayland-client xkbcommon) -c swan.c\n",
    " *   cc -std=c11 -O2 -Wl,--gc-sections -o app main.c swan.o \\\n",
    " *      $(pkg-config --libs wayland-client xkbcommon) -lm\n",
    " *\n",
    " * It contains the Wayland protocol code generated by wayland-scanner and an\n",
    " * embedded subset of JetBrains Mono Nerd Font, and part of liburing. The licences follow.\n",
]
for lic in licenses:
    preamble.append(f" *\n * ---- {lic.name} ----\n *\n")
    for line in lic.read_text().splitlines():
        preamble.append((" * " + line.replace("*/", "* /")).rstrip() + "\n")
preamble += [
    " */\n",
    "#define _GNU_SOURCE\n",
    '#include "swan.h"\n',
    "#define SWAN__INTERNAL __attribute__((unused))\n",
]

for source in sources:
    out.append(f"\n/* ==== {source.name} ==== */\n")
    if "liburing" in source.parts:
        out.append("#pragma GCC diagnostic push\n" + GNU_C)
        emit(source)
        out.append("#pragma GCC diagnostic pop\n")
    else:
        emit(source)

output.write_text("".join(preamble + out))
