#!/usr/bin/env python3
"""mkspectranet.py <spectranet>/installer spectranet.bin -- SpectraNet's 128K flash as its
installer leaves it: the boot, UI, utility and TNFS ROMs in pages 0-3 with the jump table at
3F00h, the basext, streams, msgrom, config and snapman modules in pages 4-8, and the settings
at 1FF00h (installer/getconfig.asm): DHCP, a MAC and a hostname. The rest is erased.
"""
import os
import sys

SIZE, PAGE = 0x20000, 0x1000
PARTS = [
    (0x0000, "page0.bin"), (0x1000, "page1.bin"), (0x2000, "page2.bin"), (0x3000, "page3.bin"),
    (0x3F00, "jumptable.bin"), (0x4000, "basext.module"), (0x5000, "streams.module"),
    (0x6000, "msgrom.module"), (0x7000, "config.module"), (0x8000, "snapman.module"),
]

# include/flashconf.inc: the settings block and its fields
CONFIG_ADDR = 0x1FF00
OFS_HW_ADDRESS, OFS_INITFLAGS, OFS_HOSTNAME = 0x08, 0x12, 0x13
# Locally administered: the card answers DHCP itself and the FujiNet carries the traffic,
# so this address never reaches a network.
MAC = bytes([0x02, 0x46, 0x4E, 0x5A, 0x58, 0x01])
HOSTNAME = b"fujinet"


def settings():
    block = bytearray(0x100)
    block[OFS_INITFLAGS] = 0x00                       # DHCP
    block[OFS_HW_ADDRESS:OFS_HW_ADDRESS + 6] = MAC
    block[OFS_HOSTNAME:OFS_HOSTNAME + len(HOSTNAME)] = HOSTNAME
    return block


def main():
    src, out = sys.argv[1], sys.argv[2]
    image = bytearray(b"\xff" * SIZE)
    for idx, (addr, name) in enumerate(PARTS):
        with open(os.path.join(src, name), "rb") as handle:
            data = handle.read()
        room = (PARTS[idx + 1][0] if idx + 1 < len(PARTS) else addr + PAGE) - addr
        if len(data) > room:
            sys.exit("mkspectranet.py: %s is %d bytes, more than its %d"
                     % (name, len(data), room))
        image[addr:addr + len(data)] = data
    image[CONFIG_ADDR:CONFIG_ADDR + 0x100] = settings()
    with open(out, "wb") as handle:
        handle.write(image)


if __name__ == "__main__":
    main()
