# lib/media/atari

Atari cassette image formats for `BUILD_ATARI`.

## How it fits
- `sioDisk::mount()` in [lib/device/sio/](../../device/sio/) hands a CAS or WAV to the cassette
  device in the same directory, which reads it through these files. Atari disk images are in
  [lib/media/disk/](../disk/).

## Build
ESP: globbed by `src/CMakeLists.txt`, compiled only under `BUILD_ATARI`, except `casFSK.cpp` and
`casFSKLoader.cpp`, which have no guard. PC: `FUJINET_TARGET=ATARI` uses only `casTape.h`. The
`casFSK` and `casFSKLoader` files are for the ESP32's cassette code, so on PC only their tests
build them.
