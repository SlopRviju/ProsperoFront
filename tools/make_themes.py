#!/usr/bin/env python3
# license:BSD-3-Clause
"""Makes the home-screen icons of the themes in themes/: the title's own icon in
the shades of each one.  Needs Pillow."""

import pathlib

from PIL import Image, ImageOps

HERE = pathlib.Path(__file__).resolve().parent.parent
# dark, middle, light
SHADES = {
    "neon": ("#07010f", "#d0249a", "#7df9ff"),
    "pocket": ("#0b260d", "#5c8a1c", "#e3f2b0"),
    "amber": ("#0a0500", "#d87408", "#ffe6b8"),
    "daylight": ("#2458d8", "#8fb0f6", "#ffffff"),
}


def main():
    grey = ImageOps.autocontrast(Image.open(HERE / "sce_sys" / "icon0.png").convert("L"))
    for name, (dark, middle, light) in SHADES.items():
        ImageOps.colorize(grey, dark, light, middle).save(HERE / "themes" / name / "icon0.png", optimize=True)


if __name__ == "__main__":
    main()
