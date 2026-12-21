# lib/image/zxspectrum

The ZX Spectrum screen: a bitmap and one attribute byte per 8 x 8 cell.

## How it fits
- The preset `zx-scr` in `image_formats.cpp` uses it. The screen is a `CellScreen` that
  `CellFormat` renders. It is a locked screen.
- Packet: the 6912 bytes of screen memory, the same as a `.SCR` file; the client copies them to
  4000h. First the 6144-byte bitmap, the byte for row `y` of the cell at column `cx` at
  `(y / 64) * 2048 + (y % 8) * 256 + (y / 8 % 8) * 32 + cx`. Then 768 attribute bytes, the one
  for that cell at `6144 + (y / 8) * 32 + cx`. Its bits are FLASH (always 0), BRIGHT, PAPER
  (3 bits) and INK (3 bits); a set bitmap bit shows INK.
- 256 x 192 pixels, a pixel 59 by 56 (the 7 MHz dot clock makes it about 1.05 times as wide as
  tall).

## Build
Compiled on every ESP and PC build.

## Notes
- Each 8 x 8 cell takes the pair that leaves the least error, from the 72 pairs within one
  brightness half. The pair is chosen with the error coming from the row above only for its top
  row.
