# lib/media/atari

Atari disk and cassette image formats for `BUILD_ATARI`.

## How it fits
- `discover_mediatype()` maps XEX, COM and BIN to `MEDIATYPE_XEX`, and ATR, ATX, CAS and WAV to
  their own types. `sioDisk::mount()` in [lib/device/sio/](../../device/sio/) uses that to find
  programs, and to route CAS and WAV to the cassette device instead of a disk. It tells ATR and ATX
  images apart by their headers, since either may have the wrong extension.
- `MediaTypeATR` and `MediaTypeXEX` serve `ATRMedia` and `XEXMedia` from
  [lib/media/disk/](../disk/) to `sioDisk` until the drive takes `BlockMedia` itself.
- `MediaTypeATX` reads an `ATXMedia` from the same place, and imitates the drive's timing.
- Included by [lib/media/media.h](../media.h) under `BUILD_ATARI`.

## Build
ESP: globbed by `src/CMakeLists.txt`, compiled only under `BUILD_ATARI`, except `casFSK.cpp` and
`casFSKLoader.cpp`, which have no guard. PC: `FUJINET_TARGET=ATARI`
lists every file; `tests/CasTapeTests.cpp` covers `casTape.h`, `tests/CasFSKTests.cpp` and
`tests/CasFSKLoaderTests.cpp` cover `casFSK` and `casFSKLoader`.
