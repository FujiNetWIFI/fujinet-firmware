# lib/device/mac

The Macintosh 68k device set for `BUILD_MAC`. ESP32 only.

## How it fits
- Devices derive the `virtualDevice` (alias `macDevice`) of [lib/bus/mac/](../../bus/mac/).
  HD20 images come from [lib/media/disk/](../../media/disk/); floppy images and archives from
  [lib/media/mac/](../../media/mac/), with archive decoding from
  [lib/stuffit/](../../stuffit/).
- Mounting is driven from the web UI; there is no CONFIG program and no clock or network device.
- Slot 4 holds the `macFloppy`, and slots 0-3 the `MacHD20`s the Mac sees; the unused 5-7 hold
  `MacHD20`s too. Both derive `MacDiskDrive`, which holds the drive number, the archive entry,
  and what the web UI reads.

## Build
ESP: globbed by `src/CMakeLists.txt`, compiled only under `BUILD_MAC`. Not compiled on PC.

## Notes
`floppy.h`, `modem.h` and `macFuji.h` carry `#if 0` blocks of the Apple II code they were copied
from.
- `macFuji::process()` is empty because no Fuji commands reach this bus.
