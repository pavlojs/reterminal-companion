#!/usr/bin/env python3
"""Companion's mark and wordmark in the firmware, as 1-bit bitmaps in the
form brand.h uses (gen_brand.py makes the Sticky OS ones).

    python3 firmware/tools/gen_companion.py FONTS            # writes firmware/sticky-os/src/brand/companion.h
    python3 firmware/tools/gen_companion.py FONTS --png DIR  # also each bitmap as a PNG, to look at

FONTS is a folder with GNU FreeFont 20120503's .ttf files
(https://ftp.gnu.org/gnu/freefont/freefont-ttf-20120503.zip): the wordmark
is "Companion" in FreeSans Bold, the family the screens use.

The mark's master is firmware/tools/companion/mark.png: an open ring with a
small circle in its opening, drawn for this project by an image model (GPT
Image 2.6) and cut to black and white. Each size is scaled from the master
(the wordmark from type set four times larger), cut at half grey and cropped
to its ink. The sizes: the boot screen's mark 170 px tall and its wordmark
set at 64 px; About's mark 52 px, beside the name.

Needs Python 3 with Pillow. The header is committed: building the firmware
needs none of this.
"""
import pathlib
import sys

from PIL import Image, ImageDraw, ImageFont

ROOT = pathlib.Path(__file__).resolve().parents[2]
MASTER = ROOT / "firmware" / "tools" / "companion" / "mark.png"
OUT = ROOT / "firmware" / "sticky-os" / "src" / "brand" / "companion.h"


def cut(grey):
    """Black and white at half grey, cropped to the ink."""
    bw = grey.point(lambda v: 0 if v < 128 else 255, "L")
    box = bw.point(lambda v: 255 - v).getbbox()
    return bw.crop(box).convert("1")


def mark(height):
    m = Image.open(MASTER).convert("L")
    return cut(m.resize((round(m.width * height / m.height), height), Image.LANCZOS))


def wordmark(fonts, size, text="Companion"):
    font = ImageFont.truetype(str(pathlib.Path(fonts) / "FreeSansBold.ttf"), size * 4)
    w = int(font.getlength(text)) + size * 4
    big = Image.new("L", (w, size * 6), 255)
    ImageDraw.Draw(big).text((size * 2, size), text, font=font, fill=0)
    return cut(big.resize((big.width // 4, big.height // 4), Image.LANCZOS))


def rows(img):
    """Rows of bytes, the leftmost pixel in the high bit, 1 = ink."""
    out = []
    px = img.load()
    for y in range(img.height):
        for x0 in range(0, img.width, 8):
            b = 0
            for k in range(8):
                x = x0 + k
                if x < img.width and px[x, y] == 0:
                    b |= 0x80 >> k
            out.append(b)
    return out


def main():
    args = sys.argv[1:]
    if not args or args[0].startswith("-"):
        sys.exit(__doc__)
    fonts, png = args[0], None
    if "--png" in args:
        png = pathlib.Path(args[args.index("--png") + 1])
        png.mkdir(parents=True, exist_ok=True)
    bitmaps = [
        ("COMPANION_MARK_BOOT", "the mark, 170 px tall: the boot screen", mark(170)),
        ("COMPANION_WORD_BOOT", "\"Companion\" set at 64 px: the boot screen, under the mark", wordmark(fonts, 64)),
        ("COMPANION_MARK_ABOUT", "the mark, 52 px tall: About's first page, beside the name", mark(52)),
    ]
    lines = [
        "// Companion's mark and wordmark as 1-bit bitmaps for drawBitmap(), in the",
        "// form of brand.h. Made by firmware/tools/gen_companion.py from",
        "// firmware/tools/companion/mark.png and GNU FreeFont's FreeSans Bold:",
        "// don't edit, run it again.",
        "#pragma once",
        '#include "brand.h"',
        "",
    ]
    for name, what, img in bitmaps:
        data = rows(img)
        lines.append(f"// {what}: {img.width} x {img.height}, {len(data)} bytes")
        lines.append(f"static const uint8_t {name}_BITS[] PROGMEM = {{")
        per = 16
        for i in range(0, len(data), per):
            lines.append("  " + ", ".join(f"0x{b:02x}" for b in data[i:i + per]) + ",")
        lines.append("};")
        lines.append(f"static const BrandBitmap {name} = {{{name}_BITS, {img.width}, {img.height}}};")
        lines.append("")
        if png:
            img.save(png / f"{name.lower()}.png")
    OUT.write_text("\n".join(lines), encoding="utf-8", newline="\n")
    print(f"wrote {OUT.relative_to(ROOT)}: " + ", ".join(f"{n} {i.width}x{i.height}" for n, _, i in bitmaps))


if __name__ == "__main__":
    main()
