# lib/image/v9938

The MSX2 V9938 bitmap screens: SCREEN 5 (GRAPHIC 4) and SCREEN 8 (GRAPHIC 7).

## How it fits
- The presets `msx-sc5` and `msx-sc8` in `image_formats.cpp` name `Screen5Format` and
  `Screen8Format`, `IndexedFormat`s that choose their own colors and lay the pixels out as the
  VRAM does. Both are locked screens.
- `msx-sc5` packet: 16 palette registers of 2 bytes as port 9Ah takes them (`0RRR0BBB`, then
  `00000GGG`), darkest first, then 212 rows of 128 bytes, 2 pixels a byte, the left pixel in
  the high nibble: 27168 bytes.
- `msx-sc8` packet: 212 rows of 256 bytes, one byte a pixel, green in bits 7 to 5, red in 4 to
  2 and blue in 1 and 0: 54272 bytes.
- 256 x 212 pixels, a pixel 73 by 64 (the same 5.37 MHz dot clock as `msx-sc2`).

## Build
Compiled on every ESP and PC build.

## Notes
- In SCREEN 5 a pixel of color 0 shows the backdrop unless the TP bit (bit 5 of VDP register
  8) is set, so a client sets the backdrop (register 7) to 0 or sets TP.
- SCREEN 5's 16 colors come from k-means over the picture, each snapped to the 512 the chip can
  show; a letterbox makes black one of them.
- SCREEN 8's blue is two bits, shown at the levels 0, 2, 4 and 7 of 7, so the 256 colors are 8
  levels of green and red by 4 of blue.
