# pico/roms

Prebuilt ROM images that the pico cards serve to their host machine.

## How it fits

Before each pico build, `build_pico.py` runs the board's `pico_prebuild` step, which renders the ROM
into a `rom.h` in the pico build tree with `pico/tools/rom2h.py`. The ROMs live here rather than in a
submodule, so a ROM update needs no submodule bump.

## Build

Not built here. Each ROM is built unmodified in its own repo; to update one, build it at the new
commit, copy it here, and update its row.

| ROM | Board | Source | Commit | sha256 | Size | License |
|---|---|---|---|---|---|---|
| `fujiisa.rom` | `fujiversal-isa` | `option-rom/` in [fujinet-msdos](https://github.com/FujiNetWIFI/fujinet-msdos) (NASM, `make`) | `1b70ade` | `534635ed6d4a235c685edfb757dc5c9b06a8a915be28845872564727180c3083` | 8192 | GPL-3.0 |
