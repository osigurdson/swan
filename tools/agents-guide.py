"""Make the AGENTS.md that swan init gives app folders.

Usage: agents-guide.py folder|project TEMPLATE.md FONT.json OUTPUT.md

The template has parts for one kind of folder only, between a line
<!-- folder --> or <!-- project --> and the next such line or <!-- end -->;
this keeps the kind asked for. @GLYPHS@ becomes the font's non-ASCII text
characters, so the list matches the font that ships.
"""
import json
import re
import sys
from pathlib import Path

kind = sys.argv[1]
template, font, output = (Path(a) for a in sys.argv[2:5])
if kind not in ("folder", "project"):
    raise SystemExit(f"agents-guide.py: unknown kind {kind}")

lines, keep = [], True
for line in template.read_text().splitlines():
    m = re.fullmatch(r"<!-- (folder|project|end) -->", line.strip())
    if m:
        keep = m.group(1) in (kind, "end")
        continue
    if keep:
        lines.append(line)

text = []
for g in json.loads(font.read_text())["glyphs"]:
    c = int(g["codepoint"][2:], 16)
    # ASCII is said in words. Nerd Font icons (private use) aren't listed:
    # there are too few to plan a UI around.
    if c >= 0x80 and c not in (0xA0, 0xFFFD) and not 0xE000 <= c <= 0xF8FF:
        text.append(chr(c))
glyphs = " ".join(text)
out = "\n".join(lines) + "\n"
if "@GLYPHS@" not in out:
    raise SystemExit(f"{template}: no @GLYPHS@ to fill in")
output.write_text(out.replace("@GLYPHS@", glyphs))
