# pico/roms

Prebuilt ROM images that the pico cards serve to their host machine.

## How it fits

`pico/common/tools/mkromh.py` renders each ROM as a C header in the pico build tree, never in
the source tree. A cart's `firmware/CMakeLists.txt` names its CONFIG ROM in
`fujicart_configrom()`, which makes `fujiconfigrom.h`, and its other ROMs in `fujicart_rom()`;
the S-100 card's `tools/mkpageh.py` makes its boot page and images. A fujiversal board's
`pico_prebuild` step, which `build_pico.py` runs before each pico build, makes the `rom.h` its
firmware includes. The ROMs live here rather than in a submodule, so a ROM update needs no
submodule bump.

## Build

Not built here. A ROM from FujiNet source is built in its own repo, whose CI sends it here in an
automatic pull request. For one its CI doesn't send yet, see "Never hand-edit or commit these" in
[CONTRIBUTING.md](../../CONTRIBUTING.md).

The `config-*` ROMs are each cart's CONFIG, from
[fujinet-config](https://github.com/FujiNetWIFI/fujinet-config), whose CI sends the ones it can
build. The rest wait on FujiNetWIFI/fujinet-config#423. `build-cart.sh` serves a fresh CONFIG
build instead, when it finds one.

The loaders, boot blocks, boot page, Supercharger BIOS and ZX Spectrum ROM are console code from
[fujinet-dbc-clients](https://github.com/FujiNetWIFI/fujinet-dbc-clients), whose CI sends them;
their sources below are in that repo. To try one of your own, build it there and copy it over
its name here.

| ROM | Board | Source | License |
|---|---|---|---|
| `fujiisa.rom` | `fujiversal-isa` | `option-rom/` in [fujinet-msdos](https://github.com/FujiNetWIFI/fujinet-msdos) (NASM, `make`) | GPL-3.0 |
| `config-arcadia.bin` | `arcadia` | `arcadia/` | GPL-3.0 |
| `config-astrocade.bin` | `astrocade` | `astrocade/` | GPL-3.0 |
| `config-atari-2600.bin` | `atari-2600` | `atari-2600/` | GPL-3.0 |
| `config-atari-5200.bin` | `atari-5200` | `atari5200/` | GPL-3.0 |
| `config-atari-7800.bin` | `atari-7800` | `atari7800/` | GPL-3.0 |
| `config-channelf.bin` | `channelf` | `channelf/` | GPL-3.0 |
| `config-coleco.bin` | `coleco` | `coleco/` | GPL-3.0 |
| `config-intellivision.bin` | `intellivision` | `intv/` | GPL-3.0 |
| `config-msx.rom` | `fujiversal-msx` | `msxrom/` | GPL-3.0 |
| `config-o2.bin` | `o2` | `o2/` | GPL-3.0 |
| `config-s100.bin` | `s100` | `src/s100/`, `make s100-rom/r2r` | GPL-3.0 |
| `config-sms.sms` | `sms` | `sms/` | GPL-3.0 |
| `config-studio2.st2` | `studio2` | `studio2/` | GPL-3.0 |
| `config-zxspectrum.bin` | `zxspectrum` | `src/zxspectrum/`, `make zxspectrum/r2r` (`config.fzcf`) | GPL-3.0 |
| `arbios-atari-2600.bin` | `atari-2600` | `atari-2600/testrom/arbios.asm` | GPL-3.0 |
| `bootblk-atari-7800.bin` | `atari-7800` | `atari-7800/testrom/bootblk.s`, signed by `pico/atari-7800/tools/mkbootblk.py` | GPL-3.0 |
| `bootpage-s100.bin`, `bootpage-s100.sites` | `s100` | `s100/client/bootpage.asm`, assembled twice by `s100/tools/mkpage.py` to find the patch sites | GPL-3.0 |
| `fujizx-zxspectrum.bin` | `zxspectrum` | `zxspectrum/rom/` | GPL-3.0 |
| `loader-atari-7800.bin` | `atari-7800` | `atari-7800/testrom/loader.s` | GPL-3.0 |
| `loader-nes.bin` | `nes` | `nes/testrom/loader.s` | GPL-3.0 |
| `loader-s100.bin` | `s100` | `s100/client/loader.asm` | GPL-3.0 |
| `loader-sms.bin` | `sms` | `sms/testrom/loader.asm` | GPL-3.0 |
| `spectranet.bin` | `zxspectrum`, SpectraNet mode | [spectranet](https://github.com/spectrumero/spectranet) (`make`, binutils-z80), laid out in flash pages with a settings block of FujiNet's by `pico/zxspectrum/tools/mkspectranet.py` | MIT, `spectranet-LICENSE.txt` |
