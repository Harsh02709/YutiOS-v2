"""Pack the original wallpaper pixels, glyph atlas and Yuti dock symbols for ELF."""
from pathlib import Path
import struct
import sys

from PIL import Image, ImageDraw, ImageFont

FONTS = [("Sans", 13), ("Sans", 15), ("Sans-Bold", 15), ("SansMono", 14), ("Sans", 24)]
CELL = 32


def glyphs(face, size):
    filename = f"DejaVu{face}.ttf"
    folders = [Path(prefix) / "usr/share/fonts/truetype/dejavu" for prefix in ("/", ".deps/tools")]
    path = next((p / filename for p in folders if (p / filename).exists()), None)
    if not path:
        raise SystemExit(f"Missing DejaVu font: {filename}")
    font = ImageFont.truetype(str(path), size)
    for ch in map(chr, range(32, 127)):
        tile = Image.new("L", (CELL, CELL))
        advance = 9 if face == "SansMono" else round(font.getlength(ch))
        ImageDraw.Draw(tile).text((1, size - size // 6), ch, font=font, anchor="ls", fill=255)
        yield bytes([advance]) + tile.tobytes()


def icon(index):
    # 32-unit grid rendered at 4x. The compositor tints these coverage masks.
    image = Image.new("L", (128, 128))
    pen = ImageDraw.Draw(image)
    def coords(points):
        return tuple(round(v * 4) for v in points)

    def stroke(*points, w=2):
        pen.line(coords(points), 255, width=round(w * 4), joint="curve")

    def box(x, y, right, bottom, r=2):
        pen.rounded_rectangle(coords((x, y, right, bottom)), r * 4, outline=255, width=8)

    def ring(x, y, r, w=2):
        pen.ellipse(coords((x-r, y-r, x+r, y+r)), outline=255, width=w*4)

    if index == 0:  # Files
        stroke(3, 15, 3, 8, 5, 6, 13, 6, 16, 9, 27, 9, 29, 11, 29, 15)
        box(3, 13, 29, 26)
    elif index == 1:  # Terminal
        box(3, 5, 29, 27, 4)
        stroke(8, 11, 13, 16, 8, 21)
        stroke(16, 21, 23, 21)
    elif index == 2:  # Search
        ring(14, 14, 10)
        stroke(21, 21, 28, 28, w=2.5)
    elif index == 3:  # Calculator
        box(6, 3, 26, 29, 4)
        stroke(11, 10, 21, 10)
        for x in (11, 16, 21):
            for y in (15, 19, 23):
                ring(x, y, 1.1)
    elif index == 4:  # Notes
        stroke(26, 19, 17, 28, 6, 28, 6, 4, 26, 4, 26, 19, 17, 19, 17, 28)
        stroke(10, 10, 22, 10)
        stroke(10, 15, 19, 15)
    elif index == 5:  # System
        box(3, 5, 29, 23, 3)
        stroke(10, 27, 22, 27)
        stroke(16, 22, 16, 27)
        stroke(7, 15, 11, 15, 14, 10, 18, 18, 21, 13, 25, 13, w=1.5)
    elif index == 6:  # Settings
        for x, y in ((8, 11), (16, 21), (24, 14)):
            stroke(x, 5, x, y-3)
            stroke(x, y+3, x, 27)
            ring(x, y, 3.5)
    else:  # Paint, diagonal pencil and finish stroke
        stroke(5, 22, 6, 16, 20, 3, 22, 3, 27, 8, 27, 10, 13, 23, 4, 25, 5, 22)
        stroke(17, 6, 24, 13)
        stroke(6, 16, 13, 23)
        stroke(17, 27, 28, 27)
    return image.resize((32, 32), Image.Resampling.LANCZOS).tobytes()


# This layout matches the packed resources struct in graphics/render.cpp.
# There is no offset table. Adding a font or an icon moves the wallpaper
# dimensions, so the writer and the renderer must agree on both counts.
with open(sys.argv[1], "wb") as out:
    for face, size in FONTS:
        out.writelines(glyphs(face, size))
    for app in range(8):
        out.write(icon(app))
    wallpaper = Image.open("assets/eclipse.png")
    out.write(struct.pack("<II", *wallpaper.size))
    out.write(wallpaper.tobytes("raw", "BGRX"))
