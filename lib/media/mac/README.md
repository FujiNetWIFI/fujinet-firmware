# lib/media/mac

Macintosh 68k floppy and hard-disk image formats for `BUILD_MAC`, plus StuffIt mounting. ESP32
only.

## How it fits
- `discover_mediatype()` goes by the last extension: MOOF; IMAGE and DC42; DSK and IMG; SIT, SEA,
  HQX and BIN. Whether a DSK or IMG is a floppy or an HD20 is decided by the drive in
  [lib/device/mac/](../../device/mac/) that mounts it, `macFloppy` or `MacHD20`.
- Included by [lib/media/media.h](../media.h) under `BUILD_MAC`.
- Sector images are GCR-encoded by `AppleGCRCodec` in [lib/media/disk/](../disk/).

## Build
ESP: globbed by `src/CMakeLists.txt`; compiled only under `BUILD_MAC`. PC: not compiled.

## Notes
`mediaType.cpp` ends in an `#if 0` block left from the Apple II media it was copied from.
