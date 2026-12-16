# lib/image/atari

The Atari color palette, 256 entries as atari800 shows them.

## How it fits
- `HardwarePalette` in [lib/image/](../) offers it as the `atari` palette, and its first 16 entries
  (hue 0) as `atari-gray`. Outside GTIA mode 9 the hardware ignores bit 0 of a color register, so a
  chooser offers only the even ones.
- The Atari screen modes are presets in `image_formats.cpp`, not code: `atari-gr8` to `atari-gr15`
  and the sprite thumbnail `atari-thumb`, each a settings string.

## Build
Compiled on every ESP and PC build.
