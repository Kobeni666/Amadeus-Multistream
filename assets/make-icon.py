#!/usr/bin/env python3
"""Builds assets/amadeus.ico from assets/amadeus-logo.png (needs Pillow).

The logo is a white ring on black inside a square canvas; everything outside the ring is made
transparent. Sizes < 256 are stored as 32-bit BMP/DIB entries (maximum compatibility, incl. the
Inno Setup resource compiler); 256x256 is stored as PNG, as Windows expects.

    python assets/make-icon.py
"""
import io
import struct
import sys
from pathlib import Path

from PIL import Image, ImageDraw

SIZES = (16, 24, 32, 48, 64, 128, 256)
HERE = Path(__file__).resolve().parent
SRC = HERE / "amadeus-logo.png"
OUT = HERE / "amadeus.ico"


def circular_master(src: Image.Image) -> Image.Image:
    g = src.convert("L")
    w, h = g.size
    xs = [x for x in range(w) if g.getpixel((x, h // 2)) > 128]
    ys = [y for y in range(h) if g.getpixel((w // 2, y)) > 128]
    cx, cy = (xs[0] + xs[-1]) / 2, (ys[0] + ys[-1]) / 2          # ring bounding box centre
    r = ((xs[-1] - xs[0]) + (ys[-1] - ys[0])) / 4 + 2          # ring outer radius (+ antialias)
    side = round(2 * r)
    x0, y0 = round(cx - r), round(cy - r)
    box = (x0, y0, x0 + side, y0 + side)                       # exact square
    img = src.convert("RGBA").crop(box)
    n = img.size[0]
    ss = 4                                                      # supersampled mask = smooth edge
    mask = Image.new("L", (n * ss, n * ss), 0)
    ImageDraw.Draw(mask).ellipse((0, 0, n * ss - 1, n * ss - 1), fill=255)
    img.putalpha(mask.resize((n, n), Image.LANCZOS))
    return img


def dib(img: Image.Image) -> bytes:
    """32-bit BGRA DIB for an ICO entry (bottom-up rows + 1-bit AND mask)."""
    w, h = img.size
    px = img.load()
    header = struct.pack("<IiiHHIIiiII", 40, w, h * 2, 1, 32, 0, w * h * 4, 0, 0, 0, 0)
    rows = bytearray()
    for y in range(h - 1, -1, -1):
        for x in range(w):
            r, g, b, a = px[x, y]
            rows += bytes((b, g, r, a))
    stride = ((w + 31) // 32) * 4
    and_mask = bytearray()
    for y in range(h - 1, -1, -1):
        row = bytearray(stride)
        for x in range(w):
            if px[x, y][3] < 128:
                row[x // 8] |= 0x80 >> (x % 8)
        and_mask += row
    return header + bytes(rows) + bytes(and_mask)


def main() -> int:
    master = circular_master(Image.open(SRC))
    entries = []
    for s in SIZES:
        im = master.resize((s, s), Image.LANCZOS)
        if s >= 256:
            buf = io.BytesIO()
            im.save(buf, "PNG", optimize=True)
            data = buf.getvalue()
        else:
            data = dib(im)
        entries.append((s, data))

    out = bytearray(struct.pack("<HHH", 0, 1, len(entries)))
    offset = 6 + 16 * len(entries)
    for s, data in entries:
        out += struct.pack("<BBBBHHII", 0 if s >= 256 else s, 0 if s >= 256 else s, 0, 0, 1, 32, len(data), offset)
        offset += len(data)
    for _, data in entries:
        out += data
    OUT.write_bytes(out)
    print(f"wrote {OUT} ({len(out)} bytes, sizes {', '.join(str(s) for s in SIZES)})")
    return 0


if __name__ == "__main__":
    sys.exit(main())
