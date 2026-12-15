# lib/image

Turns a JPEG, PNG or GIF byte stream into the packet a computer's screen mode loads, with no bus,
network or config dependency so it links alone into a host test.

## How it fits
- Input is an `ImageSource`: no seek, no length, 0 means end of stream. The caller adapts its
  stream (a `NetworkProtocol`, a file, memory) to one.
- One job is an `ImageConversion`. It sniffs the magic bytes, picks the `ImageDecoder`, decodes in
  source-row order into a `Resampler` (a `RowSink`) that writes the picture straight at the
  target screen's size into a `Canvas`, then the `ScreenFormat` turns the canvas into a packet.
  The canvas and the packet are the only whole-image buffers; the source image is never held.
- Format byte 0 is mono (`MonoFormat`, a 1-bit bitmap of any size, 160 x 120 by default) on every
  platform. A platform's own formats take a byte that reads as the mode's name in hex (GR10 is
  0Ah), leaving room for more; the Atari formats are in [atari/](atari/). Nothing outside the
  tests calls the library yet.
- Errors are `IMAGE_ERROR`; only the caller maps them to its own status codes.

## Build
ESP and PC both compile every `.cpp` here, `-ffp-contract=off` so the packets are the same on
both. JPEG and PNG use the ESP32 mask ROM's TJpgDec and miniz `tinfl` (`image_rom.h`), and the
vendored copies in [components_pc/](../../components_pc/) on PC. Tests: `image_tests`
(`tests/ImageTests.cpp`).

## Notes
- Limits are in `ImageLimits.h`. Past one, the result is `TOO_LARGE`, not an allocation failure.
- Whole-image buffers come from `image_alloc()` (PSRAM only on the ESP) and are owned by `ImageBuffer`.
- Packets must be byte-identical on ESP and PC; the converters use single precision floats
  because the ESP32 FPU has no double.
