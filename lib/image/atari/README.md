# lib/image/atari

The Atari color palette, 256 entries as atari800 shows them, and the VBXE overlay screen.

## How it fits
- `HardwarePalette` in [lib/image/](../) offers it as the `atari` palette, and its first 16 entries
  (hue 0) as `atari-gray`. Outside GTIA mode 9 the hardware ignores bit 0 of a color register, so a
  chooser offers only the even ones.
- The ANTIC and GTIA modes are presets in `image_formats.cpp`, not code: `atari-gr8` to
  `atari-gr15` and the sprite thumbnail `atari-thumb`, each a settings string.
- The preset `atari-vbxe` names `VBXEFormat`, an `AdaptivePaletteFormat`, for the SR overlay of
  the VideoBoard XE. The packet is 256 palette entries in CR, CG, CB order, the order that lets
  CSEL step on after each CB write, then rows of one byte a pixel.

## Build
Compiled on every ESP and PC build.

## Notes
- The overlay shows pixel 0 as transparent unless bit 2 (`no_trans`) of `VIDEO_CONTROL` is set,
  so the client sets it.
