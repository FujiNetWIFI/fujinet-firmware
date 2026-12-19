# pico/s100

FujiNet for S-100 machines: an RP2354B on an S-100 card that answers a FujiBus pipe, an Altair
FDC+-compatible floppy controller, an 88-2SIO-compatible serial pair and a boot page, and relays
them over USB CDC to an ESP32-S3 `fujiversal-s100` on the same card.

## How it fits

The ESP32-S3 side is plain `BUILD_RS232` with USB host transport; Altair `.dsk` images mount as
`MediaTypeAltair` (lib/media/rs232/), 137-byte sectors addressed by track and sector. The card
decodes four blocks from DIP switches, holds each of its cycles with PRDY until the RP answers,
and so meets the bus at any CPU speed:

- the pipe (four ports, A0h by default) carries FujiBus/SLIP from S-100 software, which is what
  fujinet-lib's `bus/s100` and CONFIG use;
- the FDC+ at 08h-0Ah runs the Altair DBL, MDBL, CP/M, Altair DOS and Disk BASIC from FujiNet
  slots 1-8 as drives 0-7;
- the 2SIO (14h by default) gives unmodified software the FujiNet modem and printer;
- the boot page (FF00h by default) streams CONFIG from the card's flash into RAM at 0100h, and
  its second entry streams the loader that boots drive 0, so no OS is needed to mount images.

Images carrying `"FNS1"` get the card's settings (pipe base, page, console, PHANTOM, drive 0
geometry) filled in as they stream.

## Build

```sh
./build.sh                          # 8080 clients -> build/client
                                    # (needs ~/Workspace/z88dk)
./build-cart.sh [--baked]           # RP2354B firmware -> build/fw-*/fujis100.uf2
                                    # (FUJI_CONFIG=CONFIG.BIN for image 0)
make -C firmware/host_test          # host tests
tools/fetch-disks.sh                # deramp minidisk/8 MB images, MDBL, a blank 8 MB image
emu/apply.sh ~/Workspace/simh-s100  # graft the card into SIMH, then: make altairz80
./run.sh burcon [--cpu z80 --mhz 4] [--async] [--native]
```

`run.sh` talks to a fujinet-pc on `$FUJINET_TCP` (default `127.0.0.1:1995`) whose BoIP port takes
one client at a time, and boots MITS images from z80pack's library with the DBL from z80pack's
`roms/`. Not built by `build_pico.py` or the ESP32 build yet.

## Notes

- All S-100 code is 8080 code, so it runs on an Altair or IMSAI as well as a Z80 card.
- The FDC+ timing is the serial-drive model: only sector cadence and step delay are real time,
  and sector data is there the moment the CPU reads it.
- Bus timing is checked only by `test_timing` against datasheet numbers; SIMH has none.
- The boot page, its patch sites and the loader the card serves come from `pico/roms/`, as
  `tools/mkpageh.py` turns them into headers; CONFIG is `pico/roms/config-s100.bin`.
