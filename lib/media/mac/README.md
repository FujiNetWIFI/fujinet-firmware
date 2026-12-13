# lib/media/mac

Macintosh 68k floppy image formats for `BUILD_MAC`, plus StuffIt mounting. ESP32 only. HD20
images are `HD20Media` and its subclasses in [lib/media/disk/](../disk/); `StuffItAdapter` here
unpacks an archive into PSRAM and serves the image inside through the one that fits it.

## How it fits
- `discover_mediatype()` goes by the last extension: MOOF; IMAGE and DC42; DSK and IMG; SIT, SEA,
  HQX and BIN. Whether a DSK or IMG is a floppy or an HD20 is decided by the drive in
  [lib/device/mac/](../../device/mac/) that mounts it, `macFloppy` or `MacHD20`.
- Included by [lib/media/media.h](../media.h) under `BUILD_MAC`.
- Sector images are GCR-encoded by `AppleGCRCodec` in [lib/media/disk/](../disk/).
- The floppy drive holds its `MediaType` in a `LegacyFloppyAdapter`, a `DiskMedia` that goes
  away when the floppy moves to `FluxMedia`.

## Build
ESP: globbed by `src/CMakeLists.txt`; compiled only under `BUILD_MAC`. PC: not compiled.

## Notes
`mediaType.cpp` ends in an `#if 0` block left from the Apple II media it was copied from.
