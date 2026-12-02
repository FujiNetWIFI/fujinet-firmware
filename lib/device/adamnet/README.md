# lib/device/adamnet

The Coleco ADAM device set for `BUILD_ADAM`.

## How it fits
- Every class derives the `virtualDevice` of [lib/bus/adamnet/](../../bus/adamnet/) and implements
  `adamnet_control_send()` and `deviceStatus()`. `adamDisk` mounts the DDP and DSK formats of
  [lib/media/disk/](../../media/disk/) from one `MediaFormats` list, which `adamFuji` also types
  directory entries from.
- `src/main.cpp` adds the printer (when enabled in config) and `platformClock`; there is no modem
  device on this platform.

## Build
ESP: globbed by `src/CMakeLists.txt`, compiled only under `BUILD_ADAM`. PC: `FUJINET_TARGET=ADAM`
lists every file.

## Notes
- `adamKeyboard` (`keyboard.cpp`) is used only behind `VIRTUAL_ADAM_DEVICES`.
- Block number `0xFACE` fills a writable DSK with `$E5`.
