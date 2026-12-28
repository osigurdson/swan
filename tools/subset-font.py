"""Make fonts/default.tvf, the built-in font, from a static monospace TTF or OTF.

Usage: subset-font.py SOURCE.ttf fonts/default.tvf

Only needed to change which characters the font has: the result is checked in, and
building swan doesn't run this. It needs Python's fonttools. The source is
JetBrainsMonoNerdFontMono-Regular.ttf from Nerd Fonts 3.5.1; the .json written next
to the font has its SHA-256. Adapted from mib's tools/subset-font.py.

The format is TVF2, little-endian:

  header   "TVF2", u16 units per em, u16 advance of every character, i16 ascender,
           i16 descender, i16 line gap, u16 number of characters, u32 total size, u32 0
  records  for each character, by code point: u32 code point, u32 where its outline
           starts, counted from the end of the records
  outline  varint number of commands, then 2 bits for each: 0 start a contour, 1 line,
           2 quadratic curve, 3 close it. Then their points (a curve has two), each
           as x and y from the point before, starting from 0, 0.

A varint is 7 bits a byte, lowest first, with the top bit set if more follow. x and y are
zigzag varints: 0, -1, 1, -2 and so on are 0, 1, 2, 3.
"""
import hashlib
import json
from pathlib import Path
import struct
import sys

from fontTools.pens.basePen import BasePen
from fontTools.pens.cu2quPen import Cu2QuPen
from fontTools.pens.recordingPen import DecomposingRecordingPen
from fontTools.ttLib import TTFont

MAX_COMMANDS = 1024  # as in src/core/tiny-font.c

CHARACTERS = sorted({
    *range(0x20, 0x7F),
    # The ranges skip what JetBrains Mono lacks: the Dutch IJ ligature, archaic Greek
    # and a few rare accented Cyrillic letters.
    *range(0xA0, 0x100),  # Western European
    *range(0x100, 0x132), *range(0x134, 0x180),  # Central European, Baltic, Turkish
    *range(0x218, 0x21C),  # Romanian
    *range(0x384, 0x38B), 0x38C, *range(0x38E, 0x3A2), *range(0x3A3, 0x3CF),  # Greek
    *range(0x401, 0x40D), *range(0x40E, 0x450), *range(0x451, 0x45D), 0x45E, 0x45F,
    0x490, 0x491,  # Cyrillic
    0x1A0, 0x1A1, 0x1AF, 0x1B0, *range(0x1EA0, 0x1EFA),  # Vietnamese
    0x1E9E,  # German capital sharp s
    # Punctuation, currencies and symbols.
    0x2010, 0x2013, 0x2014, *range(0x2018, 0x2020), 0x2022, 0x2026, 0x2032, 0x2033,
    0x2039, 0x203A, 0x20AB, 0x20AC, 0x20B4, 0x20BD, 0x2116,
    # Maths. There are 1 to 3 among the Western European ones. The font has no
    # superscript minus.
    0x2070, *range(0x2074, 0x207A), 0x2212, 0x221A, 0x221E, 0x2248, 0x2260, 0x2264, 0x2265,
    *range(0x2190, 0x2194), 0x2500, 0x2502, 0x250C, 0x2510, 0x2514, 0x2518,
    # Nerd Font icons.
    0xE0B0, 0xE0B2, 0xF00C, 0xF040, 0xF071, 0xF07B, 0xF0C7, 0xF111, 0xF15B,
    0xFFFD,  # for characters the font lacks
})


def varint(value):
    out = bytearray()
    while value > 127:
        out.append(value & 127 | 128)
        value >>= 7
    out.append(value)
    return out


class OutlinePen(BasePen):
    """BasePen resolves components and implied TrueType on-curve points."""

    def __init__(self, glyphs):
        super().__init__(glyphs)
        self.commands = []
        self.points = bytearray()
        self.at = (0, 0)

    def emit(self, command, *points):
        self.commands.append(command)
        for point in points:
            point = tuple(map(round, point))
            if any(not -32768 <= n <= 32767 for n in point):
                raise SystemExit("an outline goes past 16 bits")
            for n in (point[0] - self.at[0], point[1] - self.at[1]):
                self.points += varint(2 * n if n >= 0 else -2 * n - 1)
            self.at = point

    def _moveTo(self, p): self.emit(0, p)
    def _lineTo(self, p): self.emit(1, p)
    def _qCurveToOne(self, control, end): self.emit(2, control, end)
    def _curveToOne(self, *points): raise SystemExit("a cubic curve wasn't converted")
    def _closePath(self): self.emit(3)
    def _endPath(self): raise SystemExit("open contours aren't supported")

    def data(self):
        packed = bytearray((len(self.commands) + 3) // 4)
        for i, command in enumerate(self.commands):
            packed[i // 4] |= command << i % 4 * 2
        return varint(len(self.commands)) + packed + self.points


source, output = Path(sys.argv[1]), Path(sys.argv[2])
font = TTFont(source, recalcBBoxes=False, recalcTimestamp=False)
if "fvar" in font:
    raise SystemExit("variable fonts aren't supported; use a static one")
glyphs, cmap = font.getGlyphSet(), font.getBestCmap()
advance = font["hmtx"][cmap[ord("M")]][0]
records, outlines, manifest = bytearray(), bytearray(), []
for character in CHARACTERS:
    if character not in cmap:
        raise SystemExit(f"{source} has no U+{character:04X}")
    name = cmap[character]
    if font["hmtx"][name][0] != advance:
        raise SystemExit(f"U+{character:04X} isn't as wide as the others")
    # TrueType curves pass through unchanged. OTF's are converted, to within half a unit.
    recording, pen = DecomposingRecordingPen(glyphs), OutlinePen(glyphs)
    glyphs[name].draw(recording)
    recording.replay(Cu2QuPen(pen, max_err=0.5, all_quadratic=True))
    if len(pen.commands) > MAX_COMMANDS:
        raise SystemExit(f"U+{character:04X} has more than {MAX_COMMANDS} commands")
    records += struct.pack("<II", character, len(outlines))
    outlines += pen.data()
    manifest.append({"codepoint": f"U+{character:04X}", "source_glyph": name,
                     "commands": len(pen.commands)})
size = 24 + len(records) + len(outlines)
line = font["hhea"]
header = struct.pack("<4sHHhhhHI", b"TVF2", font["head"].unitsPerEm, advance, line.ascent,
                     line.descent, line.lineGap, len(CHARACTERS), size)
header += bytes(24 - len(header))
output.write_bytes(header + records + outlines)
output.with_suffix(".json").write_text(json.dumps({
    "family": "Swan Mono Subset",  # a changed font needs its own name; the OFL still applies
    "source_family": font["name"].getDebugName(1),
    "source_version": font["name"].getDebugName(5),
    "source_sha256": hashlib.sha256(source.read_bytes()).hexdigest(),
    "units_per_em": font["head"].unitsPerEm,
    "advance": advance,
    "glyphs": manifest,
}, indent=2) + "\n")
print(f"{output}: {len(CHARACTERS)} characters, {size} bytes")
