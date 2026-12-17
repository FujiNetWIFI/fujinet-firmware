# pico/roms

Prebuilt ROM images that the pico cards serve to their host machine.

## How it fits

`pico/common/tools/mkromh.py` renders each ROM as a C header in the pico build tree, never in
the source tree. A cart's `firmware/CMakeLists.txt` names its CONFIG ROM in
`fujicart_configrom()`, which makes `fujiconfigrom.h`. A fujiversal board's `pico_prebuild` step,
which `build_pico.py` runs before each pico build, makes the `rom.h` its firmware includes. The
ROMs live here rather than in a submodule, so a ROM update needs no submodule bump.

## Build

Not built here. Each ROM is built unmodified in its own repo; to update one, build it at the new
commit and copy it here. The commit that changes a ROM names the source commit it was built from.

The `config-*` ROMs are each cart's CONFIG, from
[fujinet-config](https://github.com/FujiNetWIFI/fujinet-config). Its CI is to bring them over in
its firmware pull request (FujiNetWIFI/fujinet-config#423). `build-cart.sh` serves a fresh CONFIG
build instead, when it finds one.

| ROM | Board | Source | License |
|---|---|---|---|
| `fujiisa.rom` | `fujiversal-isa` | `option-rom/` in [fujinet-msdos](https://github.com/FujiNetWIFI/fujinet-msdos) (NASM, `make`) | GPL-3.0 |
| `config-arcadia.bin` | `arcadia` | `arcadia/` | GPL-3.0 |
| `config-astrocade.bin` | `astrocade` | `astrocade/` | GPL-3.0 |
| `config-atari-2600.bin` | `atari-2600` | `atari-2600/` | GPL-3.0 |
| `config-atari-5200.bin` | `atari-5200` | `atari5200/` | GPL-3.0 |
| `config-atari-7800.bin` | `atari-7800` | `atari7800/` | GPL-3.0 |
| `config-channelf.bin` | `channelf` | not CONFIG: the `fujicfg` stand-in from `pico/channelf/testrom/` in this repo | GPL-3.0 |
| `config-coleco.bin` | `coleco` | `coleco/` | GPL-3.0 |
| `config-intellivision.bin` | `intellivision` | `intv/` | GPL-3.0 |
| `config-msx.rom` | `fujiversal-msx` | `msxrom/` | GPL-3.0 |
| `config-o2.bin` | `o2` | `o2/` | GPL-3.0 |
| `config-s100.bin` | `s100` | `src/s100/`, `make s100-rom/r2r` | GPL-3.0 |
| `config-sms.sms` | `sms` | `sms/` | GPL-3.0 |
| `config-studio2.st2` | `studio2` | `studio2/` | GPL-3.0 |
| `config-zxspectrum.bin` | `zxspectrum` | `src/zxspectrum/`, `make zxspectrum/r2r` (`config.fzcf`) | GPL-3.0 |
| `spectranet.bin` | `zxspectrum`, SpectraNet mode | [spectranet](https://github.com/spectrumero/spectranet) (`make`, binutils-z80), laid out in flash pages with a settings block of FujiNet's by `pico/zxspectrum/tools/mkspectranet.py` | MIT, `spectranet-LICENSE.txt` |
