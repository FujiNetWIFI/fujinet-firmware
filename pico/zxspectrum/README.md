# pico/zxspectrum

FujiNet for every ZX Spectrum from the 16K to the +3: an RP2354B card on the rear edge that
puts a 16K window of its own over the ROM and talks over USB CDC to the ESP32-S3 beside it.

## How it fits

The ESP32-S3 runs `BUILD_RS232` as the USB host: the `fujiversal-zxspectrum` board, whose zip
carries this firmware for the S3 to flash over PICOBOOT. Mounting slot 1 sends the card a 16K
Interface 2 cartridge (`.rom`, [lib/media/rom/](../../lib/media/rom/)), which the card then
serves in place of the Spectrum's ROM.

The window is 0000h-3FFFh, four 4K slots of the card's pages: the FujiNet ROM (`rom/`),
CONFIG, the mailbox, the cartridge and 128K of RAM. The card holds the internal ROM off with
/ROMCS, or with /ROM1 OE and /ROM2 OE on a +2A or +3, which it recognizes by the ROM's first
bytes. It answers ports 283Bh-2C3Bh (its pages, control, a text printer), the Kempston
joystick at 1Fh and a ZX Printer at FBh, whose dot rows go to the FujiNet printer as Epson
bit-image bands. It traps fetches of 0008h (the `%` statements), 0066h (its NMI button's menu)
and 3FF8h-3FFFh (the channels `%lprint` and `%open` make); the fetch of 007Ch pages it out
again.

At power on the FujiNet ROM copies CONFIG to 8000h and runs it on a machine with 48K or more.
Otherwise it boots slot 1, and BREAK goes to BASIC and its `%` statements. The NMI menu saves a
snapshot over N:, or runs CONFIG over a program and goes back to it.

With the SpectraNet setting (8 in `%card`) the card runs SpectraNet's own firmware
([spectranet.bin](../roms/spectranet.bin)) instead: its CPLD's ports and traps, its flash and
its W5100, whose sockets are FujiNet network devices. Its flash is saved in the RP's flash when
the writes stop. Holding the button for two seconds goes back to the FujiNet ROM until the next
power on.

Of the three DIP switches, `+3` lets the card drive /ROM2 OE on a machine whose ROM it doesn't
recognize, `OFF` leaves the Spectrum alone with every output low, and `KEMP` turns the
Kempston port off.

## Build

```sh
./build.sh                          # the ROM -> build/rom, test programs -> build/client
./build-cart.sh [--baked]           # RP2354B firmware -> build/fw-*/fujizx.uf2
make -C firmware/host_test          # host tests
emu/apply.sh ~/Workspace/mame-zx    # the card into a MAME tree; its header has the make line
./run.sh basic [--model spec128] [--async] [--show]
./run.sh all
```

`build.sh` needs z88dk (`$Z88DK`, default `~/Workspace/z88dk`). `build-cart.sh` bakes the
CONFIG in `$FUJI_CONFIG`, else `build/config.bin`, else
[config-zxspectrum.bin](../roms/config-zxspectrum.bin).

`run.sh` runs `emu/scenarios/<name>.steps` in the MAME tree at `$MAME` (ROMs from `$ROMS`)
against the fujinet-pc RS232 build in `$FNPC`, built with `FUJI_EOL="\r"`, on
`$FUJINET_TCP` (default 127.0.0.1:1950) with its web page on `$FNPC_WEB`.
`emu/zxtext.lua` reads the screen with the ROM's, the card's and CONFIG's fonts (`build-cart.sh`
takes CONFIG's from the image it bakes) and lists the steps. A scenario's header lines:

| Line | What it does |
|---|---|
| `; mount SLOT FILE[:rw]` | FILE from `build/client` or a path; `SD:PATH` is on the run's SD |
| `; sd FILE...` | files from `build/client` on the run's SD, in `zx/run/`, in no slot |
| `; model DRIVER` | spectrum (default), spec128, specpls2, specpl2a or specpls3 |
| `; ram 16k`, `; timeout SECS` | MAME's `-ram`; the run's limit, default 120 |
| `; http`, `; echo` | FNTEST.TXT at 127.0.0.1:8071; a TCP echo on 8072 |
| `; printer MODEL`, `; printout CHECK` | fujinet-pc's printer; then `tools/prncheck.py` on what it printed |
| `; snapcheck FILE KIND` | `tools/snapcheck.py` on a snapshot the run saved |
| `; settings HEX` | the card's settings, as `%card` takes them: 08 is SpectraNet mode |
| `; tnfs FILE...`, `; client PORT TEXT` | `tnfsd` on 16384 serving files from `build/client`, or `tools/tcpclient.py` sending TEXT to PORT, in a network namespace of the run's own |
| `; async` | always at real speed |

## Notes

- core1 decides a fetch's trap and byte once the address and /M1 have held for two samples,
  before the strobes, and takes the trap when /MREQ says the cycle is a fetch, not an
  interrupt acknowledge. Read timing is checked only in MAME, not on a bus.
- +3 BASIC checks its own syntax and reports only through ROM 3, so a `%` statement there is
  its syntax error: use 48 BASIC.
- The FujiNet printer gets 128 bytes at a time: the ESP's printer takes an 8-bit length.
- The W5100 is split between the cores: SpectraNet reads a command's result microseconds
  after writing it, so core1 does what the chip does at once (`zx_sn_reg_write()` in
  `firmware/include/zx_card.h`) and core0 the networking (`firmware/src/zx_w5100.c`).
- A UDP datagram must fit one FujiBus request, 376 bytes out and 1K in, so SpectraNet's TNFS
  writes of more than about 360 bytes fail.
