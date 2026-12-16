# lib/image/apple

The Apple II screens: hi-res, double hi-res color and double hi-res mono.

## How it fits
- The presets `apple2-hgr`, `apple2-dhgr` and `apple2-dhgr-mono` in `image_formats.cpp` name
  `AppleFormat`, an `IndexedFormat` that turns the pixel values into dots. The `apple2` palette,
  the 16 lo-res colors, is also usable by any description.
- The packet is the page or pages for $2000: seven dots a byte, leftmost in bit 0, bit 7 clear,
  lines in the interleaved Apple order, the screen holes zero. Double hi-res is the aux page,
  then the main page, and its dots run through aux byte 0, main byte 0, aux byte 1 and so on; a
  color pixel is four dots.
- All three are locked screens: the description may not change their size or palette.

## Build
Compiled on every ESP and PC build.

## Notes
- The palette is AppleWin's NTSC lo-res table, and the dot layout follows its RGB-card decode of
  double hi-res (dot 0 in the low bit).
