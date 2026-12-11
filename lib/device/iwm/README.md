# lib/device/iwm

The Apple II device set for `BUILD_APPLE`: SmartPort devices plus Disk II emulation.

## How it fits
- Every class derives the `virtualDevice` of [lib/bus/iwm/](../../bus/iwm/), implements the
  SmartPort verbs it supports and supplies `create_dib_reply_packet()` and
  `create_status_reply_packet()`. Both drives mount images from
  [lib/media/disk/](../../media/disk/): SmartPort as blocks, Disk II as tracks, reading a WOZ
  as it is and any image SmartPort can mount through `GCRTranslator`. `iwmFuji` types directory
  entries from SmartPort's formats plus Disk II's WOZ.
- `iwmFuji::setup()` registers itself, the networks, `platformClock`, CP/M and the disks.
  `iwmClock` maps writes to `iwm_ctrl()` and reads to `iwm_status()`.
- `src/main.cpp` adds the modem and printer before calling `SYSTEM_BUS.theFuji->setup()`.

## Build
ESP: globbed by `src/CMakeLists.txt`, compiled only under `BUILD_APPLE`. PC: `FUJINET_TARGET=APPLE`
lists every file, but `disk2.cpp` is wrapped in `#ifndef DEV_RELAY_SLIP`, which the PC build
defines, so Disk II exists only on hardware.
