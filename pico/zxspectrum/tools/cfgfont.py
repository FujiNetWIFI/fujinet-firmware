#!/usr/bin/env python3
"""cfgfont.py config.bin font.bin -- the font CONFIG draws with, out of its image, for the MAME
rig's screen reader.

CONFIG has its own 8x8 font (fujinet-config's src/zxspectrum/font.c, the Namco one since
fujinet-config #428), found by its first two characters: a blank space and the Namco '!'.
A CONFIG without it leaves no font.bin.
"""

import os
import sys

MARK = bytes(8) + bytes([0x18, 0x18, 0x18, 0x18, 0x00, 0x18, 0x18, 0x00])
SIZE = 96 * 8


def main():
    image, out = sys.argv[1:3]
    data = open(image, "rb").read()
    start = data.find(MARK)
    if start < 0 or start + SIZE > len(data):
        if os.path.exists(out):
            os.remove(out)
        return
    with open(out, "wb") as font:
        font.write(data[start:start + SIZE])


if __name__ == "__main__":
    main()
