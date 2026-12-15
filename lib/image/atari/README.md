# lib/image/atari

Atari screen formats: GR8, GR9, GR10, GR15 and the sprite thumbnail, as the YAIL client loads them.

## How it fits
- Each is a `ScreenFormat` from [lib/image/](../); `AtariScreenFormats.cpp` maps the format byte a
  client sends (`ATARI_IMAGE_FORMAT`: 08h, 09h, 0Ah and 0Fh for GR8 to GR15, 88h for the
  thumbnail; 0 is the shared mono format) to one.
- The gray modes dither a gray canvas to the grays the mode really displays. GR10 and the
  thumbnail pick colors from the Atari palette with `PaletteQuantizer`.
- The packet layouts follow the protocol of the
  [YAIL server](https://github.com/FujiNetWIFI/fujinet-yail-server).

## Build
Compiled on every ESP and PC build; nothing calls `make_atari_screen_format()` outside the tests
yet.

## Notes
- The thumbnail refuses `crop` because it always fills its 5 x 8 canvas.
