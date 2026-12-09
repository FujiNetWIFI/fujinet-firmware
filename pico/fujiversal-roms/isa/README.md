# pico/fujiversal-roms/isa

The FujiNet ISA card's option ROM, prebuilt, which the `fujiversal-isa` card serves to the PC or PCjr.

## How it fits

Before each pico build, `build_pico.py` renders `fujiisa.rom` into
`pico/fujiversal/build/isa_proto_260402/rom.h` with `pico/tools/rom2h.py` (`pico_prebuild` in
`build-platforms/platformio-fujiversal-isa.ini`). At power-on the card writes its I/O base, flags and
checksum into the image. The ROM lives here rather than in the `pico/fujiversal` submodule so that a ROM
update needs no submodule bump.

## Build

Not built here. It is `option-rom/` in [fujinet-msdos](https://github.com/FujiNetWIFI/fujinet-msdos),
built with `make` (NASM) and unmodified. To update it, build `option-rom/` at the new commit, copy
`fujiisa.rom` here, and update the table.

| | |
|---|---|
| fujinet-msdos commit | `1b70ade` |
| sha256 | `534635ed6d4a235c685edfb757dc5c9b06a8a915be28845872564727180c3083` |
| size | 8192 bytes |
| license | GPL-3.0, as fujinet-msdos |
