#!/usr/bin/env python3
"""standin.py -- write the template's stand-in client: 8K of $FF carrying only the mailbox
claim, which links and paints the mailbox but runs nothing.

    tools/standin.py out.bin
"""
import sys

if len(sys.argv) != 2:
    sys.exit("usage: standin.py <out.bin>")
img = bytearray(b"\xff" * 0x2000)
img[0x1CFC:0x1D00] = b"FUJI"
with open(sys.argv[1], "wb") as out_file:
    out_file.write(img)
