#!/usr/bin/env python3
"""Draw docs/gallery/swan-themes.gif: swan-themes going between two themes, with a
ripple in each. For make gallery. Needs slangc, a Vulkan driver, Pillow and ImageMagick.

Usage: themes-gif.py SWAN FOLDER     (the swan command, and where to put the frames)
"""
import os
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

from PIL import Image, ImageChops

ROOT = Path(__file__).resolve().parent.parent
SYNTHWAVE = ["end", "up", "left"]
THEMES = [SYNTHWAVE, SYNTHWAVE + ["left", "up", "up"]]  # the second is nord
FRAMES, HUNDREDTHS = 28, 9


def main():
    swan, folder = Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve()
    folder.mkdir(parents=True, exist_ok=True)

    def draw(job):
        theme, frame = job
        png = folder / f"themes-{theme}-{frame:02}.png"
        keys = [arg for key in THEMES[theme] for arg in ("--key", key)]
        subprocess.run([swan, "agent", "shot", "swan-themes", *keys, "--wait",
                        f"{0.02 + frame * HUNDREDTHS / 100:.2f}", "--scale", "1", "-o", png],
                       cwd=ROOT / "showcase", check=True, capture_output=True)
        return Image.open(png).convert("RGB")

    jobs = [(theme, frame) for theme in range(len(THEMES)) for frame in range(FRAMES)]
    first = draw(jobs[0])  # alone, as it builds the app
    with ThreadPoolExecutor(min(6, os.cpu_count() or 1)) as pool:
        images = [first, *pool.map(draw, jobs[1:])]

    # A GIF frame has 256 colors. Only the banner moves, so after one frame of the whole
    # window for each theme, the others are the banner alone and it gets them all.
    boxes = [ImageChops.difference(images[i - i % FRAMES], image).getbbox()
             for i, image in enumerate(images) if i % FRAMES]
    box = (min(b[0] for b in boxes), min(b[1] for b in boxes),
           max(b[2] for b in boxes), max(b[3] for b in boxes))
    colors = ["-dither", "None", "-colors", "256"]
    args = ["magick", "-loop", "0"]
    for (theme, frame), image in zip(jobs, images):
        png = folder / f"themes-{theme}-{frame:02}.png"
        if frame == 0:
            args += ["(", png, *colors, "+repage", "-set", "delay", "2", ")"]
        part = folder / f"themes-{theme}-{frame:02}-banner.png"
        image.crop(box).save(part)
        args += ["(", part, *colors, "-repage", f"{image.width}x{image.height}+{box[0]}+{box[1]}",
                 "-set", "delay", str(HUNDREDTHS), ")"]
    subprocess.run([*args, "-strip", ROOT / "docs/gallery/swan-themes.gif"], check=True)


main()
