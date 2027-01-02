# pico

Firmware for the RP2040 or RP2350 co-processor that sits in a retro machine's cartridge slot or
on its floppy port and relays bus traffic to the ESP32 running FujiNet.

## Layout
| Directory | Target | Build | Embedded by `build_pico.py` | ESP32 side | README |
|---|---|---|---|---|---|
| `intellivision/` | Intellivision cartridge on the RP2354A `fujicard` board; a fork of Minty (GPLv3), itself derived from aotta's PiRTO II (GPL-3.0); see `intellivision/PROVENANCE.md` | pico-sdk CMake in `intellivision/firmware/` | yes, for `fujiversal-intv` and `fujiversal-intv-pirto-ii-duo` | [lib/bus/rs232/](../lib/bus/rs232/) over USB CDC | yes |
| `fujiversal/` | Generic ROM-emulating cartridge for the CoCo and MSX, and the PC ISA / PCjr card, RP2350B; a git submodule | upstream Makefile, or CMake with the board passed as `BOARD` | yes, for `fujiversal-drivewire`, `fujiversal-msx` and `fujiversal-isa` | [lib/bus/drivewire/](../lib/bus/drivewire/) or [lib/bus/rs232/](../lib/bus/rs232/) over USB CDC | upstream `fujiversal/readme.md` |
| `roms/` | Prebuilt ROMs the cards serve: each cart's CONFIG, from fujinet-config; the loaders, boot blocks and boot ROMs, from fujinet-dbc-clients; and the `fujiversal-isa` card's PC / PCjr option ROM, from fujinet-msdos | not built here (each in its own repo) | input to the cart builds and the boards' prebuild steps | | yes |
| `astrocade/` | Bally Astrocade cartridge on an RP2040 `fujicade` board | `astrocade/build-cart.sh` (pico-sdk) | yes, for `fujiversal-astrocade` | [lib/bus/rs232/](../lib/bus/rs232/) over USB CDC | yes |
| `arcadia/` | Emerson Arcadia 2001 cartridge, RP2040 | `arcadia/build-cart.sh` (pico-sdk) | no | [lib/bus/rs232/](../lib/bus/rs232/) over USB CDC | yes |
| `coleco/` | ColecoVision cartridge on a stock Pico (RP2040) or the RP2350A FujiNet-ColecoVision board | `coleco/build-cart.sh` (pico-sdk) | yes, for `fujiversal-coleco-rev0` | [lib/bus/rs232/](../lib/bus/rs232/) over USB CDC | yes |
| `o2/` | Odyssey 2 and Videopac cartridge, RP2040; a fork of aotta's PicoPAC (GPL-3.0, see `o2/firmware/PROVENANCE.md`) | `o2/build-cart.sh` (pico-sdk) | yes, for `fujiversal-o2` | [lib/bus/rs232/](../lib/bus/rs232/) over USB CDC | yes |
| `channelf/` | Fairchild Channel F Videocart on an RP2040 `fujichannelf` board | `channelf/build-cart.sh` (pico-sdk) | no | [lib/bus/rs232/](../lib/bus/rs232/) over USB CDC | yes |
| `nes/` | NES cartridge on an RP2354B with two 512K SRAMs for PRG and CHR | `nes/build-cart.sh` (pico-sdk) | no | [lib/bus/rs232/](../lib/bus/rs232/) over USB CDC | yes |
| `studio2/` | RCA Studio II cartridge on an RP2354B; serves the CDP1861's display raster itself | `studio2/build-cart.sh` (pico-sdk) | no | [lib/bus/rs232/](../lib/bus/rs232/) over USB CDC | yes |
| `sms/` | Sega Master System cartridge on an RP2354B with 1 MB of SRAM | `sms/build-cart.sh` (pico-sdk) | no | [lib/bus/rs232/](../lib/bus/rs232/) over USB CDC | yes |
| `atari-7800/` | Atari 7800 cartridge on an RP2354B with 512K of SRAM | `atari-7800/build-cart.sh` (pico-sdk) | no | [lib/bus/rs232/](../lib/bus/rs232/) over USB CDC | yes |
| `atari-5200/` | Atari 5200 cartridge on an RP2354B serving the window itself, behind a 74HCT541 | `atari-5200/build-cart.sh` (pico-sdk) | yes, for `fujiversal-atari5200` | [lib/bus/rs232/](../lib/bus/rs232/) over USB CDC | yes |
| `s100/` | S-100 card (Altair, IMSAI) on an RP2354B: a FujiBus pipe, an Altair FDC+ whose drives are FujiNet slots, an 88-2SIO for the modem and printer, and a boot page that loads CONFIG | `s100/build-cart.sh` (pico-sdk) | yes, for `fujiversal-s100` | [lib/bus/rs232/](../lib/bus/rs232/) over USB CDC | yes |
| `trs80m1/` | TRS-80 Model I card on an RP2354B, in place of the Expansion Interface: 32K of RAM, an FD1771 whose drives are FujiNet slots, the EI's latches, printer port and RS-232 board, and a FujiBus pipe | `trs80m1/build-cart.sh` (pico-sdk) | yes, for `fujiversal-trs80m1` | [lib/bus/rs232/](../lib/bus/rs232/) over USB CDC | yes |
| `zxspectrum/` | ZX Spectrum card on an RP2354B, every model from the 16K to the +3: a window of its own over the ROM with the FujiNet ROM, CONFIG, `%` statements in BASIC, Interface 2 cartridges, an NMI menu and the ZX Printer, or SpectraNet's own firmware on a W5100 of FujiNet network devices | `zxspectrum/build-cart.sh` (pico-sdk) | yes, for `fujiversal-zxspectrum` | [lib/bus/rs232/](../lib/bus/rs232/) over USB CDC | yes |
| `template/` | The cartridge a new bring-up starts from: an 8K ROM window on an RP2354B, built and host-tested but run by no console | `template/build-cart.sh` (pico-sdk) | no | [lib/bus/rs232/](../lib/bus/rs232/) over USB CDC | yes |
| `common/` | FujiBus codec, its USB CDC transport and a CDC-only USB device, shared by the cartridges | compiled into each cart's pico-sdk build | no | [lib/bus/rs232/](../lib/bus/rs232/) over USB CDC | [common/](common/) |
| `atari-2600/` | Atari 2600 cartridge on the RP2354A Fujiversal-Atari2600 Rev1 board, serving the 4K window itself, in `atari-2600/firmware/`; beside it, gtortone's PlusCart-Pico port (RP2040), which it borrows the bus technique and mappers from | `atari-2600/build-cart.sh` (pico-sdk); PlusCart-Pico per its README, no project ini tracked | yes, for `fujiversal-atari2600` | [lib/bus/rs232/](../lib/bus/rs232/) over USB CDC | [atari-2600/firmware/](atari-2600/firmware/); upstream README for PlusCart-Pico |
| `coco/` | Early CoCo cartridge, RP2040 | pico-sdk CMake | no | [lib/bus/drivewire/](../lib/bus/drivewire/) over a PIO UART | [coco/](coco/) |
| `mac/` | Macintosh 68k floppy-port emulation on the `fujimac-rev0` board, RP2040 | pico-sdk CMake | no | [lib/bus/mac/](../lib/bus/mac/) over a 2 Mbaud UART | [mac/](mac/) |
| `tools/cmpfw.py` | Builds the cartridge firmwares at two git refs into `build/cmpfw/` and names the functions whose code differs, so a refactor can show its binaries did not change | | no | | |

## How it fits
- On a Fujiversal board the ESP32-S3 is the USB host and the cartridge is a CDC device. FujiBus
  packets (`FujiBusPacket`) travel over that link into the RS232 or DriveWire bus; the ESP32 side
  is `ACMChannel` and `fnUsbHost` in [lib/hardware/](../lib/hardware/).
- The cartridge image is built by `build_pico.py` during the ESP32 build, written as
  `fn_pico_blob_data.cpp` into the env's build directory (`src/CMakeLists.txt` adds it to the
  sources), and flashed over PICOBOOT at boot by `fnPicoUpdater` when it differs from the image
  recorded in NVS. `docs/fujiversal-flashing.md` describes the sequence;
  the `pico_*` keys that drive it are documented in `platformio-ini-files/platformio.common.ini`.
- `fujiversal/` is a git submodule; `build.sh` checks it out if it is missing.
- A new cartridge starts from `template/`; `docs/pico-cart-bringup.md` walks through it.
- The code a card's console runs, its loaders, boot blocks and bring-up clients, is in
  [fujinet-dbc-clients](https://github.com/FujiNetWIFI/fujinet-dbc-clients), whose CI sends the
  ROMs the firmware embeds to `roms/`. It builds against a pinned commit of this repo and
  makes its equates from each cart's `fuji_mailbox.h`, so only add to a mailbox: never move or
  reuse a name, address or value in use, and bump the cart's `FN_PROTO_VER` to break one. The
  rigs here run its clients from a checkout beside this one (`FUJINET_CLIENTS`), built against
  this tree.

## Build
A board ini with `pico_src` set needs an ARM GCC toolchain with newlib and libstdc++, CMake, Ninja
and a pico-sdk checkout with its tinyusb submodule (`PICO_SDK_PATH`), or `FUJINET_SKIP_PICO=1` to
build the ESP32 side alone. `build.sh` checks for them before it starts the build and offers to install
what it can; the versions are the `pico_*` keys in `platformio-ini-files/platformio.common.ini`. The other directories
build standalone with their own scripts and are exercised by the pico cartridges workflow.
`make pico-de-coco` at the repository root runs the CoCo cart's already-configured build directory.

## Notes
Every `build` directory under here is generated and git-ignored.
