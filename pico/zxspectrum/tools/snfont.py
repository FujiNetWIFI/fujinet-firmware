#!/usr/bin/env python3
"""snfont.py spectranet.bin font42.bin -- SpectraNet's 42-column font for the MAME rig's screen
reader: 8 bytes a character from the space, each glyph in the top 5 bits (syslib/ui_charset.asm
upstream), found by its space and '!', so a rebuilt image still works.
"""

import sys

FIRST, LAST = 0x20, 0x7E
MARK = bytes(8) + bytes([0x20, 0x20, 0x20, 0x20, 0x20, 0x00, 0x20, 0x00])


def main():
    image = open(sys.argv[1], "rb").read()
    start = image.find(MARK)
    if start < 0:
        sys.exit("snfont.py: no 42-column font in %s" % sys.argv[1])
    with open(sys.argv[2], "wb") as handle:
        handle.write(image[start:start + (LAST - FIRST + 1) * 8])


if __name__ == "__main__":
    main()
