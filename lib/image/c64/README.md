# lib/image/c64

The Commodore 64 hires bitmap screen: a bitmap and one screen RAM byte of two colors per 8 x 8
cell.

## How it fits
- The preset `c64-hires` in `image_formats.cpp` uses it. The screen is a `CellScreen` that
  `CellFormat` renders. It is a locked screen.
- Packet: 9000 bytes. First the 8000-byte bitmap, the byte for row `y` of the cell at column `cx`
  at `(y / 8) * 320 + cx * 8 + y % 8`. Then 1000 screen RAM bytes, the one for that cell at
  `8000 + (y / 8) * 40 + cx`; its high nibble is the color of a set bitmap bit, its low nibble
  the color of a clear one. The client copies the bitmap to its bitmap base and the 1000 bytes
  to screen RAM, for example 2000h and 0400h in VIC bank 0.
- 320 x 200 pixels, a pixel 15 by 16 (the 7.88 MHz dot clock of a PAL machine makes it about
  0.94 times as wide as tall).

## Build
Compiled on every ESP and PC build.

## Notes
- A cell may show any two of the 16 colors.
- The palette is Colodore's.
