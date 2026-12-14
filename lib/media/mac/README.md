# lib/media/mac

Macintosh 68k StuffIt mounting and directory entry types for `BUILD_MAC`. ESP32 only. Disk
images are in [lib/media/disk/](../disk/); `StuffItAdapter` here unpacks an archive into PSRAM
and serves the image inside through the `HD20Media` class that fits it.

## How it fits
- `discover_mediatype()` goes by the last extension: MOOF; IMAGE and DC42; DSK and IMG; SIT, SEA,
  HQX and BIN. Whether a DSK or IMG is a floppy or an HD20 is decided by the drive in
  [lib/device/mac/](../../device/mac/) that mounts it, `macFloppy` or `MacHD20`.
- Included by [lib/media/media.h](../media.h) under `BUILD_MAC`.
- The floppy takes a `StuffItAdapter` as the backing media of a `Disk35Translator`, as it does
  any other Mac block image.

## Build
ESP: globbed by `src/CMakeLists.txt`; compiled only under `BUILD_MAC`. PC: not compiled.

## Notes
`mediaType.cpp` ends in an `#if 0` block left from the Apple II media it was copied from.
