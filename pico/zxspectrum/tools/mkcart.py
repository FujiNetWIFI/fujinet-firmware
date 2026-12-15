#!/usr/bin/env python3
"""mkcart.py -- a client binary into a 16K Interface 2 cartridge image, padded with FFh.

    mkcart.py prog.bin prog.rom
"""

import sys

SIZE = 16384


def main():
    source, image = sys.argv[1:3]
    data = bytearray(open(source, "rb").read())
    if len(data) > SIZE or not data or data[0] != 0xF3:
        sys.exit("mkcart.py: %s must be 1-%d bytes starting with DI" % (source, SIZE))
    open(image, "wb").write(data + b"\xFF" * (SIZE - len(data)))


if __name__ == "__main__":
    main()
