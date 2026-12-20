#!/usr/bin/env python3
"""Render each program the book shows to figures/NAME.png, headless.

Uses tutorial/shot.c in place of the Wayland window, so every figure is the
real program drawn by the real library.   python3 docs/figures.py
"""
import os, subprocess, tempfile
from pathlib import Path
from PIL import Image

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent
POLLS = {"meter": 60, "cache": 42, "focus": 1, "readings": 2}
SOURCES = {p.stem: p for d in ("tutorial/src", "listings") for p in (HERE / d).glob("*.c")}

SOURCES["search"] = ROOT / "examples/search.c"
(HERE / "figures").mkdir(exist_ok=True)
subprocess.run(["make", "-s", "-C", str(ROOT), "all"], check=True)
lib = [HERE / "tutorial/shot.c", *sorted((ROOT / "components").glob("*.c")),
       *(ROOT / "src" / f"{s}.c" for s in ("ui", "edit", "layout", "themes", "canvas", "tiny-font")),
       ROOT / ".build/generated/font-default.c"]
env = {k: v for k, v in os.environ.items() if k != "SWAN_THEME"}
with tempfile.TemporaryDirectory() as t:
    for name, src in sorted(SOURCES.items()):
        exe, raw = Path(t) / name, Path(t) / (name + ".raw")
        subprocess.run(["cc", "-std=c11", "-O1", f"-I{ROOT}/include", f"-I{ROOT}/src",
                        f"-I{ROOT}/.build/generated", "-o", exe, src, *lib, ROOT / ".build/libswan.a", "-lm"], check=True)
        subprocess.run([exe], check=True, env={**env, "SHOT_OUT": str(raw),
                       "SHOT_POLLS": str(POLLS.get(name, 1)),
                       "SHOT_SEARCH": "1" if name == "search" else ""})
        head, px = raw.read_bytes().split(b"\n", 1)
        Image.frombytes("RGBA", tuple(map(int, head.split())), px, "raw", "BGRA") \
            .convert("RGB").save(HERE / "figures" / f"{name}.png")
        print("figure", name)
