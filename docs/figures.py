#!/usr/bin/env python3
"""Render each program the book shows to figures/NAME.png, headless.

Uses tutorial/shot.c in place of the Wayland window, so every figure is the
real program drawn by the real library. Shaders are built and drawn by the swan
command instead, which needs slangc and a Vulkan driver.

    python3 docs/figures.py             every figure
    python3 docs/figures.py pond gpu-   only those with these in their names
"""
import os, re, subprocess, sys, tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from PIL import Image, ImageChops

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent
TICKS = {"meter": 60, "cache": 42, "focus": 1, "readings": 2}
TIMES = {"pond": 3}  # seconds, for the shader programs
SOURCES = {p.stem: p for d in ("tutorial/src", "listings") for p in (HERE / d).glob("*.c")}

# Where the mouse has been in the shader programs: the state after it, for the
# one that they start with.
MOUSE = {"pond": (".dropped = -9,", ".x = -0.4f, .y = -0.1f, .dropped = 1.4f,")}
SIZES = {"dock-bar": "640x32"}
POINTERS = {}
CLICKS = {"dock-corner": "210x24"}
SCREENS = {"dock-corner": (68, 84, 106)}  # behind a transparent window

# The steps in the layout and color chapters: each file is the inside of a draw
# function, after a comment with the window sizes to draw it at. NAME.c gives
# step-NAME.png, and a second size step-NAME-2.png. 240x48:nord draws in that theme,
# and 240x48@clicks=1 starts from that state. Three aren't state: mouse=60x20 puts the
# mouse there, click=60x20 clicks there, and padding=0 is the window's own. A step can hold whole functions instead;
# without a draw it gets one that calls it, and +NAME puts another step's first.
STEP = """#include "swan.h"
#include "swan-icons.h"
#include <stdio.h>
#include <string.h>
struct counter { int clicks; bool open; int size, volume, bass, picked, tab, guests; float x, y; char name[32], note[200]; };
%s
int main(void)
{
	struct counter counter = { %s };
	return sw_run(&(sw_app){ .draw = draw, .state = &counter, .theme = "%s"%s });
}
"""
BODY = "static void draw(sw_ui *ui, void *data)\n{\n\t(void)data;\n%s}\n"


def program(path, theme, state):
    head, code = path.read_text().split("\n", 1)
    if not re.match(r"static \w+ \w+\(|SW_SHADER\(", code):
        code = BODY % code
    for name in re.findall(r"\+([\w-]+)", head):
        first = path.with_name(name + ".c").read_text().split("\n", 1)[1]
        code = first.split("static void draw(")[0] + code
    if "SW_SHADER(" in code:
        code += BODY % "\tsw_shader(ui, pond, sw_s.flex_1);\n"
    elif "void draw(" not in code:
        fields = ("x", "y") if "float *x" in code else ("volume",)
        call = re.findall(r"^static \w+ (\w+)", code, re.M)[-1]
        args = ", ".join(f"&((struct counter *)data)->{f}" for f in fields)
        code += BODY % f"\t{call}(ui, {args});\n"
    start = {"volume": "40", "bass": "70", "x": "0.3", "y": "0.6", "note": '"Buy milk, bread and coffee.\\nCall Ana."', **dict(s.split("=") for s in state.split(",") if s)}
    style = f", .style = sw_s.p({start.pop('padding')})" if "padding" in start else ""
    start.pop("mouse", None)
    start.pop("click", None)
    return STEP % (code, ", ".join(f'.{k} = "{v}"' if k == "name" else f".{k} = {v}" for k, v in start.items()), theme or "dark", style)


STEPS = {}
for path in sorted((HERE / "tutorial/steps").glob("*.c")):
    head = path.read_text().split("\n", 1)[0]
    for i, (size, theme, state) in enumerate(
            re.findall(r"(\d+x\d+)(?::([\w-]+))?(?:@([\w=,.]+))?", head)):
        name = f"step-{path.stem}" + (f"-{i + 1}" if i else "")
        STEPS[name], SIZES[name] = program(path, theme, state), size
        extra = dict(s.split("=") for s in state.split(",") if s)
        POINTERS[name], CLICKS[name] = extra.get("mouse", ""), extra.get("click", "")
SOURCES["search"] = ROOT / "examples/search.c"
SOURCES["swan-themes"] = ROOT / "showcase/swan-themes.c"
(HERE / "figures").mkdir(exist_ok=True)
subprocess.run(["make", "-s", "-C", str(ROOT), "all", "dist"], check=True)
lib = [HERE / "tutorial/shot.c", *sorted((ROOT / "src/components").glob("*.c")),
       *(ROOT / "src/core" / f"{s}.c" for s in ("io", "work", "task", "channel", "channel-io", "ui", "edit", "layout", "themes", "palette", "system-theme",
                                                    "canvas", "path", "tiny-font")),
       ROOT / ".build/generated/font-default.c"]
env = {k: v for k, v in os.environ.items() if k != "SWAN_THEME"}
env["HOME"] = env["XDG_STATE_HOME"] = "/nonexistent"  # not the desktop's theme
cc = ["cc", "-std=c11", "-O1", f"-I{ROOT}/include", f"-I{ROOT}/src/core", f"-I{ROOT}/.build/generated",
      f"-I{ROOT}/third_party/liburing/include"]


def shader(tmp, name, src):
    """A folder of its own, since swan builds the .c files beside each other."""
    app = tmp / f"swan-{name}"
    app.mkdir()
    (app / ".swan-local").write_text(str(ROOT))
    code = Path(src).read_text()
    if name in SIZES:
        w, h = SIZES[name].split("x")
        code = code.replace(".draw = draw", f".width = {w}, .height = {h}, .draw = draw")
    if name in MOUSE:
        assert MOUSE[name][0] in code, name
        code = code.replace(*MOUSE[name])
    (app / "app.c").write_text(code)
    built = subprocess.run([ROOT / "cli/swan", "build", "app"], cwd=app, capture_output=True, text=True)
    if built.returncode:
        sys.exit(f"{name}: {built.stderr}")
    subprocess.run([app / "app"], check=True, env={**env, "SWAN_SHOT_SCALE": "2",
                   "SWAN_SHOT_TIME": str(TIMES.get(name, 0)), "SWAN_SHOT": str(app / "app.png")})
    Image.open(app / "app.png").convert("RGB").save(HERE / "figures" / f"{name}.png")
    return name


def figure(tmp, objects, name, src):
    if "SW_SHADER(" in Path(src).read_text():
        return shader(tmp, name, src)
    exe, raw = tmp / name, tmp / (name + ".raw")
    subprocess.run([*cc, "-o", exe, src, *objects, ROOT / ".build/libswan.a", "-lm"], check=True)
    subprocess.run([exe], check=True, env={**env, "SHOT_OUT": str(raw),
                   "SHOT_SIZE": SIZES.get(name, ""),
                   "SHOT_MOUSE": POINTERS.get(name, ""),
                   "SHOT_CLICK": CLICKS.get(name, ""),
                   "SHOT_TICKS": str(TICKS.get(name, 1)),
                   "SHOT_SEARCH": "1" if name == "search" else ""})
    head, px = raw.read_bytes().split(b"\n", 1)
    image = Image.frombytes("RGBA", tuple(map(int, head.split())), px, "raw", "BGRA")
    if name in SCREENS:  # the colours are premultiplied
        clear = ImageChops.invert(image.getchannel("A"))
        screen = Image.composite(Image.new("RGB", image.size, SCREENS[name]), Image.new("RGB", image.size), clear)
        image = ImageChops.add(image.convert("RGB"), screen)
    image.convert("RGB").save(HERE / "figures" / f"{name}.png")
    return name


with tempfile.TemporaryDirectory() as t, ThreadPoolExecutor(os.cpu_count()) as pool:
    tmp = Path(t)
    for name, code in STEPS.items():
        SOURCES[name] = tmp / f"{name}.c"
        SOURCES[name].write_text(code)
    SOURCES = {name: src for name, src in SOURCES.items()
               if not sys.argv[1:] or any(part in name for part in sys.argv[1:])}
    objects = [tmp / f"lib-{src.stem}.o" for src in lib]
    list(pool.map(lambda job: subprocess.run([*cc, "-c", "-o", *job], check=True), zip(objects, lib)))
    objects += sorted((ROOT / ".build/obj").glob("uring-*.o"))
    for name in pool.map(lambda job: figure(tmp, objects, *job), sorted(SOURCES.items())):
        print("figure", name)
