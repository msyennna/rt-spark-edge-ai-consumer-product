#!/usr/bin/env python3
"""Generate StudySense 1-bpp Flash bitmap fonts (src/ui_fonts.cpp).

Source typefaces (both SIL Open Font License 1.1):
  - Inter (variable) for UI labels, body copy, titles and the hero heading.
  - JetBrains Mono for live numeric values and dense diagnostics text.

Usage (from the repository root, requires Pillow on the host machine):
    python tools/gen_ui_fonts.py            # regenerate src/ui_fonts.cpp
    python tools/gen_ui_fonts.py --preview  # also print per-font metrics

Glyphs are rendered with FreeType's monochrome rasterizer (Pillow "1" mode)
so every pixel is crisp 1-bit with no anti-aliasing. Each glyph is stored as
a row-major, MSB-first bitmap tightly cropped to its ink box; per-glyph
offsets describe where that ink box sits relative to the pen position on the
baseline. ASCII 0x20..0x7E only.
"""
from __future__ import annotations

import argparse
import os
import sys

try:
    from PIL import Image, ImageDraw, ImageFont
except ImportError as exc:  # pragma: no cover - host tool only
    sys.stderr.write("Pillow is required: pip install pillow\n")
    raise SystemExit(1) from exc

REPO_ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT_CPP = os.path.join(REPO_ROOT, "src", "ui_fonts.cpp")

# Verified on this workstation (host-only generation inputs; not shipped).
_FONT_DIR = os.environ.get(
    "STUDYSENSE_FONT_DIR",
    r"C:\Users\amaru\AppData\Local\Programs\@granoladesktop\resources\ui-media",
)
INTER_VF = os.path.join(_FONT_DIR, "Inter-Variable-c8O0ljhh.ttf")
JB_MONO = os.path.join(_FONT_DIR, "JetBrainsMono-Medium-pYQm08-g.ttf")

FIRST_CHAR = 0x20
LAST_CHAR = 0x7E
CHAR_COUNT = LAST_CHAR - FIRST_CHAR + 1

# (C++ symbol, ttf path, variable axis instance or None, pixel size)
FONT_SPECS = [
    ("kFontTiny",  INTER_VF, "SemiBold", 9),   # pills: LIVE / MUTE / OK / WAIT / ERR
    ("kFontLabel", INTER_VF, "SemiBold", 10),  # micro labels, tags, footer hints
    ("kFontBody",  INTER_VF, "Regular",  12),  # subtitles, descriptive copy
    ("kFontTitle", INTER_VF, "Bold",     13),  # wordmark / screen title
    ("kFontHero",  INTER_VF, "Bold",     15),  # hero status heading
    ("kFontMono",  JB_MONO,  None,       9),   # diagnostics lines
    ("kFontValue", JB_MONO,  None,       11),  # live tile values
]

FONT_TAGS = {
    "kFontTiny": "Tiny",
    "kFontLabel": "Label",
    "kFontBody": "Body",
    "kFontTitle": "Title",
    "kFontHero": "Hero",
    "kFontMono": "Mono",
    "kFontValue": "Value",
}

# Targeted bearing corrections applied after rasterization, keyed by
# (C++ font symbol, character) -> x_off.  Inter SemiBold 9 px rasterizes 'T'
# with x_off = -1 inside a 6-px advance (ink at -1..3), so it collides with
# the preceding glyph and overhangs the left padding in Tiny labels ("MUTE",
# "MOTION", "NEXT WINDOW", "AHT21", "TEMP / RH").  Placing the 5-px cap at
# x_off = 1 centres it inside the advance cell (ink at 1..5) without changing
# glyph count, bitmap pool size or advance widths.
X_OFF_OVERRIDES = {
    ("kFontTiny", "T"): 1,
}


def load_font(path: str, size: int, variation: str | None) -> ImageFont.FreeTypeFont:
    font = ImageFont.truetype(path, size)
    if variation is not None:
        font.set_variation_by_name(variation)
    return font


def rasterize_glyph(font: ImageFont.FreeTypeFont, code: int, size: int) -> dict:
    """Render one ASCII glyph at anchor 'ls' (left, baseline) in 1-bit mode."""
    ch = chr(code)
    pad_x = 2 * size
    pad_top = 2 * size
    canvas_w = 4 * size
    canvas_h = 4 * size
    img = Image.new("1", (canvas_w, canvas_h), 0)
    draw = ImageDraw.Draw(img)
    draw.fontmode = "1"
    draw.text((pad_x, pad_top), ch, fill=1, font=font, anchor="ls")
    advance = int(round(font.getlength(ch)))
    bbox = img.getbbox()
    if bbox is None:
        return {"w": 0, "h": 0, "adv": max(advance, 0), "xo": 0, "yo": 0, "rows": []}
    x0, y0, x1, y1 = bbox
    w = x1 - x0
    h = y1 - y0
    rows = []
    for y in range(y0, y1):
        byte = 0
        for x in range(x0, x1):
            byte = (byte << 1) | (1 if img.getpixel((x, y)) else 0)
        stride_bytes = (w + 7) // 8
        # Store rows padded to whole bytes, MSB first, unused low bits zero.
        # row bits occupy the high part of the row's byte span.
        row = byte
        total_bits = stride_bytes * 8
        row <<= (total_bits - w)
        rows.append(row)
    return {
        "w": w,
        "h": h,
        "adv": max(advance, 0),
        "xo": x0 - pad_x,
        "yo": y0 - pad_top,
        "rows": rows,
    }


def build_font(symbol: str, ttf: str, variation: str | None, size: int) -> dict:
    font = load_font(ttf, size, variation)
    ascent, descent = font.getmetrics()
    glyphs = [rasterize_glyph(font, code, size) for code in range(FIRST_CHAR, LAST_CHAR + 1)]
    for code, glyph in zip(range(FIRST_CHAR, LAST_CHAR + 1), glyphs):
        override = X_OFF_OVERRIDES.get((symbol, chr(code)))
        if override is not None:
            glyph["xo"] = override
            if glyph["w"] and (override < 0 or override + glyph["w"] > glyph["adv"]):
                raise ValueError("x_off override out of bounds for %s %r"
                                 % (symbol, chr(code)))
    # Cap height is measured from the tallest flat uppercase glyph ('H').
    h_glyph = glyphs[ord("H") - FIRST_CHAR]
    cap_height = -h_glyph["yo"] if h_glyph["h"] else 0
    line_height = ascent + descent
    return {
        "symbol": symbol,
        "tag": FONT_TAGS[symbol],
        "size": size,
        "ascent": ascent,
        "descent": descent,
        "line_height": line_height,
        "cap_height": cap_height,
        "glyphs": glyphs,
    }


def build_all_fonts() -> list[dict]:
    return [build_font(*spec) for spec in FONT_SPECS]


def glyph_bytes(glyph: dict) -> bytes:
    stride = (glyph["w"] + 7) // 8
    out = bytearray()
    for y in range(glyph["h"]):
        row = glyph["rows"][y]
        for b in range(stride):
            out.append((row >> (8 * (stride - 1 - b))) & 0xFF)
    return bytes(out)


def emit_cpp(fonts: list[dict]) -> str:
    lines: list[str] = []
    lines.append("// AUTO-GENERATED FILE -- do not edit by hand.")
    lines.append("// Regenerate with:  python tools/gen_ui_fonts.py")
    lines.append("//")
    lines.append("// StudySense 1-bpp Flash bitmap fonts (ASCII 0x20..0x7E only).")
    lines.append("// Glyph bitmaps rasterized (monochrome, no anti-aliasing) from:")
    lines.append("//   - Inter (variable), SIL Open Font License 1.1")
    lines.append("//     https://github.com/rsms/inter")
    lines.append("//   - JetBrains Mono, SIL Open Font License 1.1")
    lines.append("//     https://github.com/JetBrains/JetBrainsMono")
    lines.append("//")
    lines.append("// Bitmap layout: row-major, MSB-first, stride = (width + 7) / 8 bytes")
    lines.append("// per row; bits outside the glyph width are zero.")
    lines.append('#include "ui_fonts.h"')
    lines.append("")
    lines.append("namespace {")
    for fi, f in enumerate(fonts):
        tag = f["tag"]
        pool: list[int] = []
        meta: list[str] = []
        for g in f["glyphs"]:
            data = glyph_bytes(g)
            offset = len(pool)
            pool.extend(data)
            meta.append(
                "    {%2u, %2u, %2u, %3d, %3d, %5uu},"
                % (g["w"], g["h"], g["adv"], g["xo"], g["yo"], offset)
            )
        lines.append("")
        lines.append("// %s: %d px, ascent %d, descent %d, cap height %d, line height %d"
                     % (f["symbol"], f["size"], f["ascent"], f["descent"], f["cap_height"], f["line_height"]))
        if pool:
            lines.append("const uint8_t kPool%s[%d] = {" % (tag, len(pool)))
            for i in range(0, len(pool), 16):
                chunk = ", ".join("0x%02X" % b for b in pool[i:i + 16])
                lines.append("    " + chunk + ",")
            lines.append("};")
        else:
            lines.append("const uint8_t kPool%s[1] = {0};" % tag)
        lines.append("const UiGlyph kGlyphs%s[%d] = {" % (tag, CHAR_COUNT))
        lines.extend(meta)
        lines.append("};")
    lines.append("")
    lines.append("}  // namespace")
    lines.append("")
    for f in fonts:
        tag = f["tag"]
        lines.append(
            "const UiFont %s = {kGlyphs%s, kPool%s, 0x%02Xu, 0x%02Xu, %u, %u, %u};"
            % (f["symbol"], tag, tag, FIRST_CHAR, LAST_CHAR, f["line_height"], f["ascent"], f["cap_height"])
        )
    lines.append("")
    return "\n".join(lines)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--preview", action="store_true", help="print per-font metrics")
    args = parser.parse_args()

    for path in (INTER_VF, JB_MONO):
        if not os.path.isfile(path):
            sys.stderr.write("Missing source font: %s\nSet STUDYSENSE_FONT_DIR.\n" % path)
            return 1

    fonts = build_all_fonts()
    cpp = emit_cpp(fonts)
    with open(OUT_CPP, "w", encoding="ascii", newline="\n") as handle:
        handle.write(cpp)

    if args.preview:
        for f in fonts:
            total = sum(len(glyph_bytes(g)) for g in f["glyphs"])
            print("%-11s %2dpx ascent=%2d descent=%2d line=%2d cap=%2d pool=%5d B"
                  % (f["symbol"], f["size"], f["ascent"], f["descent"],
                     f["line_height"], f["cap_height"], total))
    print("Wrote %s (%d bytes)" % (os.path.relpath(OUT_CPP, REPO_ROOT), len(cpp)))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
