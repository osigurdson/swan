"""Make include/swan-icons.h from Lucide's SVG files.

Usage: make-icons.py LUCIDE_STATIC_DIR third_party/lucide/LICENSE include/swan-icons.h

LUCIDE_STATIC_DIR is the unpacked lucide-static package from npm. Only needed to update
the icons: the header is checked in. Each icon becomes one path, in SVG's own notation, on
a grid of 24 by 24 with lines 2 wide. Circles, rectangles and lines become paths too.
"""
import json
import re
import sys
import xml.etree.ElementTree as ET
from pathlib import Path

source, license_file, output = (Path(a) for a in sys.argv[1:4])
version = json.loads((source / "package.json").read_text())["version"]


def num(n):
    text = f"{float(n):.3f}".rstrip("0").rstrip(".")
    return "0" if text in ("", "-0") else text


def ellipse(cx, cy, rx, ry):
    r = f"{num(rx)} {num(ry)} 0 1 0"
    return (f"M{num(cx - rx)} {num(cy)}a{r} {num(2 * rx)} 0"
            f"a{r} {num(-2 * rx)} 0z")


def rect(x, y, w, h, rx, ry):
    if not rx or not ry:
        return f"M{num(x)} {num(y)}h{num(w)}v{num(h)}h{num(-w)}z"
    rx, ry = min(rx, w / 2), min(ry, h / 2)
    a, w, h = f"a{num(rx)} {num(ry)} 0 0 1 ", w - 2 * rx, h - 2 * ry
    x_, y_, _x, _y = num(rx), num(ry), num(-rx), num(-ry)
    return (f"M{num(x + rx)} {num(y)}h{num(w)}{a}{x_} {y_}v{num(h)}{a}{_x} {y_}"
            f"h{num(-w)}{a}{_x} {_y}v{num(-h)}{a}{x_} {_y}z")


def path(element):
    kind = element.tag.split("}")[1]
    get = lambda *names: [float(element.get(n, 0)) for n in names]
    known = {"path": "d", "circle": "cx cy r fill", "ellipse": "cx cy rx ry",
             "rect": "x y width height rx ry", "line": "x1 y1 x2 y2", "polyline": "points"}
    if kind not in known or set(element.attrib) - set(known[kind].split()):
        raise SystemExit(f"can't convert {kind} {element.attrib}")
    if kind == "path":
        d = re.sub(r"\s+", " ", element.get("d").strip())
        # A path starts from 0, 0, so a first m is as good as an M, but not once it
        # follows another path. The points after it are still relative.
        n = r"[ ,]*(-?(?:\d+\.?\d*|\.\d+))"
        first = re.match("m" + n + n + r"[ ,]*", d)
        if first:
            rest = d[first.end():]
            line = "l" if re.match(r"[-.\d]", rest) else ""
            d = f"M{first[1]} {first[2]}{line}{rest}"
        return d
    if kind == "circle":
        cx, cy, r = get("cx", "cy", "r")
        # A filled dot smaller than its line is drawn whole by the line alone.
        if element.get("fill") and r > 1:
            raise SystemExit("can't convert a filled circle")
        return ellipse(cx, cy, r, r)
    if kind == "ellipse":
        return ellipse(*get("cx", "cy", "rx", "ry"))
    if kind == "rect":
        x, y, w, h, rx, ry = get("x", "y", "width", "height", "rx", "ry")
        return rect(x, y, w, h, rx or ry, ry or rx)
    if kind == "line":
        return "M{} {}L{} {}".format(*map(num, get("x1", "y1", "x2", "y2")))
    points = re.findall(r"-?[\d.]+", element.get("points"))
    return "M" + "L".join(f"{x} {y}" for x, y in zip(points[::2], points[1::2]))


lines = []
for file in sorted((source / "icons").glob("*.svg")):
    root = ET.parse(file).getroot()
    if root.get("viewBox") != "0 0 24 24" or root.get("stroke-width") != "2":
        raise SystemExit(f"{file} has another grid or line width")
    data = "".join(map(path, root))
    if not re.fullmatch(r"[MmLlHhVvCcSsQqTtAaZz0-9 .,-]+", data):
        raise SystemExit(f"{file} has a path with something unknown in it")
    name = file.stem.replace("-", "_")
    # A macro costs nothing to compile until it is used, even in a debug build.
    lines.append(f'#define sw_icon_{name} "{data}"\n')
notice = "".join(f" * {line}".rstrip() + "\n" for line in license_file.read_text().splitlines())
output.write_text(f"""/** @defgroup icons The Lucide icons, from swan-icons.h, for sw_icon and sw_s.icon
 *
 *     #include "swan.h"
 *     #include "swan-icons.h"
 *
 *     sw_icon(ui, sw_icon_wifi);
 *     sw_btn(ui, "Save", sw_s.icon(sw_icon_save));
 *
 * This file is long and has nothing but icons, so search it instead of reading
 * it: swan agent docs icons wifi. They look as on https://lucide.dev/icons, with
 * _ for - in their names. An app only has the icons it uses in it. */
/* Lucide version {version}, made by tools/make-icons.py. Include this notice with an
 * app that uses them:
 *
{notice} */
#ifndef SWAN_ICONS_H
#define SWAN_ICONS_H

/* clang-format off */
{"".join(lines)}/* clang-format on */

#endif
""")
print(f"{output}: {len(lines)} icons from Lucide {version}, {output.stat().st_size} bytes")
