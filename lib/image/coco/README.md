# lib/image/coco

The CoCo 3's GIME color palette, 64 entries.

## How it fits
- `HardwarePalette` in [lib/image/](../) offers it as the `gime` palette. Every entry is a color
  of an RGB monitor, indexed by register value: bit 5 R1, bit 4 G1, bit 3 B1, bit 2 R0, bit 1 G0,
  bit 0 B0, a channel being `2 * high + low`.
- The CoCo screens are presets in `image_formats.cpp`, not code: `coco-pmode4` and
  `coco3-320`, plain `IndexedFormat` rows. They are not locked screens, so a description may give
  them another size or fewer colors.

## Build
Header only.
