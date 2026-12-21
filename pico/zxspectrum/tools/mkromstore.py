#!/usr/bin/env python3
"""mkromstore.py -- the ROM store Harlequin-FN's RP serves from (main.c, FUJIZX_HARLEQUIN): eight
64K sets at 1 MB in its flash, as Don Superfo's 29F040 holds them -- each set four 16K banks,
1FFD bit 2 and 7FFD bit 4 choosing.

    mkromstore.py ROM... [-o romstore.uf2] [--bin romstore.bin]

Each ROM fills the next set: a 512K image (his superfo_128_29F040.bin) is eight sets, 64K one
(+2A / +3: ROMs 0-3), 32K one repeated twice (128K: ROMs 0-1), 16K one repeated four times
(48K). The UF2 writes absolute flash addresses (picotool load, or a BOOTSEL drive); sets not
given are left erased, which the firmware skips.
"""
import argparse
import struct
import sys

STORE_ADDR = 0x10100000            # XIP_BASE + ROMSTORE_OFF
SET_SIZE = 0x10000
SETS = 8
UF2_FAMILY_ABSOLUTE = 0xE48BFF57   # RP2350: write the address as given
UF2_MAGIC = (0x0A324655, 0x9E5D5157, 0x0AB16F30)
UF2_FLAG_FAMILY = 0x00002000
UF2_PAYLOAD = 256


def sets_from(path):
    data = open(path, 'rb').read()
    if len(data) == SET_SIZE * SETS:
        return [data[idx * SET_SIZE:(idx + 1) * SET_SIZE] for idx in range(SETS)]
    if len(data) in (0x4000, 0x8000, SET_SIZE):
        return [data * (SET_SIZE // len(data))]
    sys.exit('mkromstore: %s: %d bytes; want 16K, 32K, 64K or 512K' % (path, len(data)))


def uf2(image, base):
    blocks = [image[off:off + UF2_PAYLOAD] for off in range(0, len(image), UF2_PAYLOAD)]
    out = bytearray()
    for num, payload in enumerate(blocks):
        header = struct.pack('<8I', UF2_MAGIC[0], UF2_MAGIC[1], UF2_FLAG_FAMILY,
                             base + num * UF2_PAYLOAD, UF2_PAYLOAD, num, len(blocks),
                             UF2_FAMILY_ABSOLUTE)
        out += header + payload.ljust(476, b'\0') + struct.pack('<I', UF2_MAGIC[2])
    return bytes(out)


def main():
    parser = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    parser.add_argument('roms', nargs='+')
    parser.add_argument('-o', dest='out', default='romstore.uf2')
    parser.add_argument('--bin', dest='bin_out')
    args = parser.parse_args()

    sets = []
    for path in args.roms:
        sets += sets_from(path)
    if len(sets) > SETS:
        sys.exit('mkromstore: %d sets; the store holds %d' % (len(sets), SETS))
    for idx, rom in enumerate(sets):
        if rom[0] == 0xFF and rom[1] == 0xFF:
            sys.exit('mkromstore: set %d starts FFh FFh: the firmware would take it for erased' % idx)
    image = b''.join(sets)
    open(args.out, 'wb').write(uf2(image, STORE_ADDR))
    if args.bin_out:
        open(args.bin_out, 'wb').write(image)
    print('mkromstore: %d set(s), %dK at 0x%08X -> %s' % (len(sets), len(image) // 1024, STORE_ADDR,
                                                          args.out))


if __name__ == '__main__':
    main()
