# Copyright (c) 2026 Nukora
# This Source Code Form is subject to the terms of the
# Mozilla Public License, v. 2.0.
# If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

"""Nukora's application icon from one square PNG (256x256 or larger, transparent
background welcome):

    python tools/make_icon.py my_icon.png

writes frontend/qt/icons/nukora.png (256x256, the window icon) and
frontend/qt/icons/nukora.ico (16 to 256 px, the .exe icon on Windows).
Without an argument it draws the stand-in icon. Needs Pillow (pip install pillow)."""
import os
import sys

from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "..", "frontend", "qt", "icons")
SIZES = [16, 20, 24, 32, 40, 48, 64, 96, 128, 256]


def stand_in():
    """A plain rounded tile with an N made of square pixels (replace it)."""
    s = 256
    img = Image.new("RGBA", (s, s), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    d.rounded_rectangle((8, 8, s - 8, s - 8), radius=48, fill=(36, 40, 56, 255))
    px = 24  # the N on a 7x7 grid of square pixels
    grid = ["X.....X", "XX....X", "X.X...X", "X..X..X", "X...X.X", "X....XX", "X.....X"]
    ox = oy = (s - 7 * px) // 2
    for y, row in enumerate(grid):
        for x, c in enumerate(row):
            if c == "X":
                d.rectangle((ox + x * px, oy + y * px, ox + (x + 1) * px - 1, oy + (y + 1) * px - 1),
                            fill=(236, 240, 248, 255))
    return img


def main():
    img = Image.open(sys.argv[1]).convert("RGBA") if len(sys.argv) > 1 else stand_in()
    if img.width != img.height:
        side = max(img.width, img.height)  # pad to a square, centred, transparent
        square = Image.new("RGBA", (side, side), (0, 0, 0, 0))
        square.paste(img, ((side - img.width) // 2, (side - img.height) // 2))
        img = square
    os.makedirs(OUT, exist_ok=True)
    img.resize((256, 256), Image.LANCZOS).save(os.path.join(OUT, "nukora.png"))
    img.resize((256, 256), Image.LANCZOS).save(os.path.join(OUT, "nukora.ico"), sizes=[(n, n) for n in SIZES])
    print("wrote", os.path.normpath(OUT))


if __name__ == "__main__":
    main()
