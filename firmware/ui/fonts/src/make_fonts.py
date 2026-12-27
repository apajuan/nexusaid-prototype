#!/usr/bin/env python3
"""Makes the screen fonts (nx_*.c) and the icon fonts (nx_i*.c, nx_icons.h).

    python3 make_fonts.py <folder for downloads>

Text: Google Sans Flex, SIL Open Font License 1.1 (OFL.txt here).
Icons: Material Symbols Rounded (filled), Apache License 2.0, one SVG each in
icons/. To add an icon, put its SVG there (viewBox 0 -960 960 960) and run this.

Needs: fonttools (pip), and npm for lv_font_conv 1.5.3.
"""
import re, subprocess, sys, urllib.request
from pathlib import Path

from fontTools.fontBuilder import FontBuilder
from fontTools.pens.transformPen import TransformPen
from fontTools.pens.cu2quPen import Cu2QuPen
from fontTools.pens.ttGlyphPen import TTGlyphPen
from fontTools.svgLib.path import parse_path
from fontTools.ttLib import TTFont
from fontTools.varLib.instancer import instantiateVariableFont

URL = ("https://raw.githubusercontent.com/google/fonts/main/ofl/googlesansflex/"
       "GoogleSansFlex%5BROND%2Copsz%2Cslnt%2Cwdth%2Cwght%5D.ttf")
HERE = Path(__file__).resolve().parent
OUT = HERE.parent
TMP = Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else sys.exit(__doc__)
TMP.mkdir(parents=True, exist_ok=True)

TEXT = "0x20-0x7E,0xB0,0x2212"          # ASCII, degree sign, minus sign
BIG = "0x20,0x2D,0x30-0x39,0x48,0x49,0x4C,0x4F"  # digits, "-", HI and LO
# name, weight, size, characters
FONTS = [
    ("r16", 500, 16, TEXT), ("s16", 600, 16, TEXT),
    ("r18", 400, 18, TEXT), ("s18", 600, 18, TEXT),
    ("r20", 400, 20, TEXT), ("s20", 600, 20, TEXT),
    ("s22", 650, 22, TEXT), ("s26", 600, 26, TEXT), ("s28", 600, 28, TEXT),
    ("m32", 500, 32, TEXT), ("m40", 500, 40, TEXT), ("m48", 500, 48, TEXT),
    ("m64", 500, 64, BIG), ("s52", 600, 52, "0x41,0x4E,0x64,0x65,0x69,0x73,0x75,0x78"),  # s52: NexusAid
    ("m88", 500, 88, BIG), ("m112", 500, 112, BIG),
]
STATUS = ["bt", "btoff", "sd", "bat", "batlow", "chg"]
ICONS = [("i22", 22, STATUS), ("i24", 24, None), ("i28", 28, None), ("i34", 34, None), ("i48", 48, ["drop", "bt"])]


def conv(ttf, size, rng, name):
    out = OUT / f"nx_{name}.c"
    subprocess.run(["npx", "--yes", "lv_font_conv@1.5.3", "--font", str(ttf), "--size", str(size), "--bpp", "4",
                    "--format", "lvgl", "--no-compress", "-r", rng, "--lv-include", "lvgl.h", "-o", str(out)],
                   check=True, cwd=TMP)
    t = out.read_text().replace(str(ttf), ttf.name).replace(str(out), out.name)
    out.write_text(t)
    print(out.name, len(t) // 1024, "KB source")


src = TMP / "GoogleSansFlex.ttf"
if not src.exists():
    urllib.request.urlretrieve(URL, src)
for w in sorted({f[1] for f in FONTS}):
    p = TMP / f"text{w}.ttf"
    if not p.exists():
        instantiateVariableFont(TTFont(src), dict(opsz=18, wdth=100, wght=w, ROND=0, slnt=0)).save(p)
for name, w, size, rng in FONTS:
    conv(TMP / f"text{w}.ttf", size, rng, name)

# Icons: one glyph each, on a 960 unit square, from U+E000 up in name order.
names = sorted(p.stem for p in (HERE / "icons").glob("*.svg"))
code = {n: 0xE000 + i for i, n in enumerate(names)}
glyphs = {".notdef": TTGlyphPen(None).glyph()}
for n in names:
    pen = TTGlyphPen(None)
    flip = TransformPen(Cu2QuPen(pen, 1.0), (1, 0, 0, -1, 0, 0))
    for d in re.findall(r' d="([^"]+)"', (HERE / "icons" / f"{n}.svg").read_text()):
        parse_path(d, flip)
    glyphs[n] = pen.glyph()
fb = FontBuilder(960, isTTF=True)
fb.setupGlyphOrder([".notdef"] + names)
fb.setupCharacterMap({c: n for n, c in code.items()})
fb.setupGlyf(glyphs)
glyf = fb.font["glyf"]
fb.setupHorizontalMetrics({g: (960, getattr(glyf[g], "xMin", 0) or 0) for g in glyphs})
fb.setupHorizontalHeader(ascent=960, descent=0)
fb.setupNameTable({"familyName": "nx icons", "styleName": "Regular"})
fb.setupOS2(sTypoAscender=960, sTypoDescender=0, usWinAscent=960, usWinDescent=0)
fb.setupPost()
fb.save(TMP / "icons.ttf")
for name, size, only in ICONS:
    conv(TMP / "icons.ttf", size, ",".join(hex(code[n]) for n in (only or names)), name)

h = ["// Made by src/make_fonts.py. Icon names and their characters in the nx_i* fonts.", "#pragma once", "",
     "// clang-format off", "#define NX_ICONS(X) \\"]
for n in names:
    utf = "".join(f"\\x{b:02X}" for b in chr(code[n]).encode())
    h.append(f'  X({n}, "{utf}")' + (" \\" if n != names[-1] else ""))
h += ["", "namespace ui::icon {", "#define X(n, s) constexpr const char* n = s;", "NX_ICONS(X)", "#undef X",
      "}  // namespace ui::icon", ""]
(OUT / "nx_icons.h").write_text("\n".join(h))
