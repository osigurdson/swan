#!/usr/bin/env python3
"""Render each program the book shows to figures/NAME.png, headless.

Uses tutorial/shot.c in place of the Wayland window, so every figure is the
real program drawn by the real library.   python3 docs/figures.py
"""
import os, subprocess, tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from PIL import Image

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent
POLLS = {"meter": 60, "cache": 42, "focus": 1, "readings": 2}
SOURCES = {p.stem: p for d in ("tutorial/src", "listings") for p in (HERE / d).glob("*.c")}

# The same program again in a window of another size.
SIZES = {"layout-responsive-wide": "680x190", "layout-responsive-tiny": "100x50"}

for name in SIZES:
    SOURCES[name] = HERE / "tutorial/src" / (name.rsplit("-", 1)[0] + ".c")
SOURCES["search"] = ROOT / "examples/search.c"
(HERE / "figures").mkdir(exist_ok=True)
subprocess.run(["make", "-s", "-C", str(ROOT), "all"], check=True)
lib = [HERE / "tutorial/shot.c", *sorted((ROOT / "components").glob("*.c")),
       *(ROOT / "src" / f"{s}.c" for s in ("ui", "edit", "layout", "themes", "canvas", "tiny-font")),
       ROOT / ".build/generated/font-default.c"]
env = {k: v for k, v in os.environ.items() if k != "SWAN_THEME"}
cc = ["cc", "-std=c11", "-O1", f"-I{ROOT}/include", f"-I{ROOT}/src", f"-I{ROOT}/.build/generated"]


def figure(tmp, objects, name, src):
    exe, raw = tmp / name, tmp / (name + ".raw")
    subprocess.run([*cc, "-o", exe, src, *objects, ROOT / ".build/libswan.a", "-lm"], check=True)
    subprocess.run([exe], check=True, env={**env, "SHOT_OUT": str(raw),
                   "SHOT_SIZE": SIZES.get(name, ""),
                   "SHOT_POLLS": str(POLLS.get(name, 1)),
                   "SHOT_SEARCH": "1" if name == "search" else ""})
    head, px = raw.read_bytes().split(b"\n", 1)
    Image.frombytes("RGBA", tuple(map(int, head.split())), px, "raw", "BGRA") \
        .convert("RGB").save(HERE / "figures" / f"{name}.png")
    return name


with tempfile.TemporaryDirectory() as t, ThreadPoolExecutor(os.cpu_count()) as pool:
    tmp = Path(t)
    objects = [tmp / f"lib-{src.stem}.o" for src in lib]
    list(pool.map(lambda job: subprocess.run([*cc, "-c", "-o", *job], check=True), zip(objects, lib)))
    for name in pool.map(lambda job: figure(tmp, objects, *job), sorted(SOURCES.items())):
        print("figure", name)
