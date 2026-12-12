# pico/roms

Prebuilt ROM images that the pico cards serve to their host machine.

## How it fits

`pico/common/tools/mkromh.py` renders each ROM as a C header in the pico build tree, never in
the source tree. A cart's `firmware/CMakeLists.txt` names its CONFIG ROM in
`fujicart_configrom()`, which makes `fujiconfigrom.h`. A fujiversal board's `pico_prebuild` step,
which `build_pico.py` runs before each pico build, makes the `rom.h` its firmware includes. The
ROMs live here rather than in a submodule, so a ROM update needs no submodule bump.

## Build

Not built here. Each ROM is built unmodified in its own repo.

The `config-*` ROMs are CONFIG for the carts, from the directory of the same name in
[fujinet-config](https://github.com/FujiNetWIFI/fujinet-config) (`atari5200/`, `atari7800/` and
`intv/` for `atari-5200`, `atari-7800` and `intellivision`). Its CI is to update them in its
firmware pull request (FujiNetWIFI/fujinet-config#423); until then, copy a new build here and
name the CONFIG commit in the commit message. `config-channelf.bin` is still the `fujicfg`
stand-in from [channelf/](../channelf/)'s `testrom/`. `build-cart.sh` serves a fresh CONFIG
build instead, when it finds one.

To update another ROM, build it at the new commit, copy it here, and update its row.

| ROM | Board | Source | Commit | sha256 | Size | License |
|---|---|---|---|---|---|---|
| `fujiisa.rom` | `fujiversal-isa` | `option-rom/` in [fujinet-msdos](https://github.com/FujiNetWIFI/fujinet-msdos) (NASM, `make`) | `1b70ade` | `534635ed6d4a235c685edfb757dc5c9b06a8a915be28845872564727180c3083` | 8192 | GPL-3.0 |
