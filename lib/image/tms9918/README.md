# lib/image/tms9918

The TMS9918 Graphics II screen, shared by every machine built on that chip.

## How it fits
- The presets `adam-gr2` and `msx-sc2` in `image_formats.cpp` are the same row. The screen is a
  `CellScreen` that `CellFormat` renders. It is a locked screen.
- Packet: 12288 bytes of VRAM for the client to copy in. First the 6144-byte pattern table at
  0000h, then the 6144-byte color table at 2000h, both in Graphics II order: three 2 KB banks of
  256 patterns of 8 bytes, the byte for row `y` of the cell at column `cx` at
  `(y / 64) * 2048 + ((y / 8) % 8 * 32 + cx) * 8 + y % 8`. A set pattern bit shows the color
  byte's high nibble, a clear one its low nibble; both are 1 to 15. The client fills the name
  table (1800h) with 0 to 255 three times.
- 256 x 192 pixels, a pixel 73 by 64 (the 5.37 MHz dot clock makes it about 1.14 times as wide
  as tall).

## Build
Compiled on every ESP and PC build.

## Notes
- Each 8 x 1 cell takes the color pair that leaves the least error before Floyd-Steinberg runs
  across it, 120 pairs a cell, so it is the slowest format here. With `dither=none` no error is
  carried and each cell takes the pair nearest its pixels.
- The error is passed on left to right on every row, unlike the serpentine ditherer of the
  other formats.
