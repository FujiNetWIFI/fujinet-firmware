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
commit, copy it here, and update its row.

The `config-*` ROMs are each cart's CONFIG, from
[fujinet-config](https://github.com/FujiNetWIFI/fujinet-config). Its CI is to bring them over in
its firmware pull request (FujiNetWIFI/fujinet-config#423). `build-cart.sh` serves a fresh CONFIG
build instead, when it finds one. A commit is unrecorded where the header the ROM replaced did
not name one.

| ROM | Board | Source | Commit | sha256 | Size | License |
|---|---|---|---|---|---|---|
| `fujiisa.rom` | `fujiversal-isa` | `option-rom/` in [fujinet-msdos](https://github.com/FujiNetWIFI/fujinet-msdos) (NASM, `make`) | `1b70ade` | `534635ed6d4a235c685edfb757dc5c9b06a8a915be28845872564727180c3083` | 8192 | GPL-3.0 |
| `config-arcadia.bin` | `arcadia` | `arcadia/` | `14c99e6` | `10e2d2f316d2868f138f477421354061849dbfb4d9be0f3df069c47366aaf021` | 8192 | GPL-3.0 |
| `config-astrocade.bin` | `astrocade` | `astrocade/` | unrecorded | `321e8df5342f08b22c4986c60d18b0fffde9485d4b613a23e1e54a94545b9a0f` | 8192 | GPL-3.0 |
| `config-atari-2600.bin` | `atari-2600` | `atari-2600/` | `4d4e866` | `28867bdc3f3abcaa5fd8bd7950138688ffad289313919869add6c7922afd96a4` | 16384 | GPL-3.0 |
| `config-atari-5200.bin` | `atari-5200` | `atari5200/` | `7aa38dc` | `8654ba69c0b9e366afd7ea0eb09ca05a8e0fe41dc8767deb4698750a534aa171` | 32768 | GPL-3.0 |
| `config-atari-7800.bin` | `atari-7800` | `atari7800/` | unrecorded | `9a24e2aa280b99181f2203392e62af6b9cb4fb5b976255ae28c7b416300c7415` | 32768 | GPL-3.0 |
| `config-channelf.bin` | `channelf` | not CONFIG: the `fujicfg` stand-in from `pico/channelf/testrom/` in this repo | — | `3c770577895b7b159ce35d166b288ac54372fe0a8dca45d6976cb4989ec28015` | 16384 | GPL-3.0 |
| `config-coleco.bin` | `coleco` | `coleco/` | `83015c9` | `d4dc41a206d6d4bac9bd79f90d9c036fb1bbcdfec1a974b8595839cba71b8979` | 32768 | GPL-3.0 |
| `config-intellivision.bin` | `intellivision` | `intv/` | unrecorded | `a73b7cea12284f41daa459c548269d33104af7c7b986ea35d9519b53b6a8ad26` | 26602 | GPL-3.0 |
| `config-o2.bin` | `o2` | `o2/` | unrecorded | `38cc0315b97cbf01710298d3807860c221889b9a422841a7aaeebfa5ea5769a1` | 25600 | GPL-3.0 |
| `config-s100.bin` | `s100` | `src/s100/`, `make s100-rom/r2r` | unrecorded | `da8a00086ed08c4c1a2576406428f02361387aafc9d6a0d5a808c3b727d707a1` | 19660 | GPL-3.0 |
| `config-sms.sms` | `sms` | `sms/` | unrecorded | `9ad1d4ef9f88880be128fbb79b97cad39fa3b965e3110496b5d4852d91a7dd92` | 32768 | GPL-3.0 |
| `config-studio2.st2` | `studio2` | `studio2/` | unrecorded | `9ab6ae29a731c5d96db146f93801016173da93150f5b8c7fbb33a2310b84f401` | 6656 | GPL-3.0 |
