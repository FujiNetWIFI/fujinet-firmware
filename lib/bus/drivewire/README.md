# lib/bus/drivewire

Tandy CoCo and Dragon DriveWire bus for `BUILD_COCO`: the DriveWire protocol over UART, USB
CDC-ACM or the Becker port (Bus-over-IP), dispatched by opcode rather than by device address.

## How it fits
- Selected by `BUILD_COCO` in [lib/bus/bus.h](../bus.h); devices live in
  [lib/device/drivewire/](../../device/drivewire/).
- There is no daisy chain: disks are reached as `theFuji->diskDrive<drivewireDisk>(n)`,
  `op_net` creates one `drivewireNetwork` per unit on first use, `op_clock` calls
  `platformClock` directly and the printer is handed over with `setPrinter()`. `rotateDevices()`
  only queues a disk swap, which `service()` hands to `drivewireFuji::rotate_disks()` between
  requests.
- The bus also exchanges `FujiBusPacket` frames from [lib/bus/](../FujiBusPacket.h) with the
  companion on the link (the RP2350 cartridge, pmd85pico or a PMD 85 emulator), on serial and
  Bus-over-IP alike.

## Build
ESP: globbed by `src/CMakeLists.txt`, compiled only under `BUILD_COCO`; `FUJINET_OVER_USB` is
derived from the pinmap's UART assignment. PC: `FUJINET_TARGET=COCO` lists both source files and
uses `BoIPChannel`.

## Notes
`BUILD_COCO` is the one platform where the native wire types `u16ne_t`, `u24ne_t` and `u32ne_t`
in `include/global_types.h` are big-endian.
