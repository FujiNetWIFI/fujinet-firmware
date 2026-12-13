# `pico/o2/firmware` — the RP2040 cartridge

A fork of Andrea Ottaviani's [aotta/PicoPAC](https://github.com/aotta/PicoPAC)
(GPL-3.0) with the FujiNet mailbox added — see `PROVENANCE.md` for what is
vendored, what is not, and the licence position.

**It builds and links; it has never run on hardware.** There is no Odyssey 2 and
no cartridge board here yet, so everything below is verified by construction and
by the emulator, not by a console.

```sh
../build-cart.sh            # FujiNet build -> firmware/build/PicoPAC_cart.uf2
../build-cart.sh --stock    # stock PicoPAC, as a regression check
```

`build-cart.sh` bakes `build/config.bin`, else `fujinet-config/o2/build/config.bin`
(or `$FUJI_CLIENT`), else `pico/roms/config-o2.bin`.

Upstream files sit flat at the root; everything FujiNet adds is under `src/`,
`include/` and `host_test/`, so an upstream merge stays a readable diff. The
FujiBus codec and its USB transport come from [pico/common/](../../common/).

| File | Role |
|---|---|
| `include/fuji_mailbox.h` | the mailbox address map; single source of truth |
| `include/o2map.h`, `src/o2map.c` | how a raw cart image maps into the program window |
| `src/fuji_cart.c` | core1's write ring, painting the mailbox into the running and the staged table, and the swap |
| `src/fujinet.c` | the mailbox service and the DBC push receiver |
| `src/fujiboot.c` | loads the baked-in console client at power-up: legacy into `rom_table`, APPBANK from its own RAM copy |
| `host_test/` | desktop gate for the mapper, the APPBANK decode and the staged-image logic |

## How it hangs together

Reads cost the bus loop nothing. The mailbox is painted straight into
`rom_table[]`, so serving it is the same instruction that already serves ROM —
by the time core1 sees the read, the byte is ROM as far as it is concerned.

Writes are recorded by core1 into a ring and acted on by core0, so the bus loop
stays a poll. The console cannot start a second transaction before it sees
ACKSEQ, so the ring only ever has to hold one.

Booting a game is a **pointer swap**, not a copy. The image is laid into whichever
of `rom_table` and `new_rom_table` is not running, and core1 flips `fuji_rom` (and
an APPBANK image's `fuji_app`) when it sees the console fetch the cartridge reset
vector — because this cartridge cannot reset the Odyssey 2 (there is no reset line
on the connector), so the swap has to happen on the restart the player initiates,
and it has to be atomic against a running console. Until then the running image
keeps the status page: pokes go to its table, and to the staged one only if that
image claims the mailbox. A game that does not claim it keeps its own bytes.

```sh
make -C host_test
# and against real images:
../build/host_test/test_o2map ../build/*.bin
```

## Still to come

- **Hardware.** Nothing here has met a console. The o2em model in `../emu/` is
  the reference this was ported from, and it has been exercised against a real
  `fujinet-pc-rs232` for a mailbox round trip, a network mount-and-boot and a
  full browse — but an emulator agreeing with itself is not a bring-up.
- **Console power sensing.** The ESP32-S3 is the USB host, so its VBUS powers
  this cartridge long before the console does; the Intellivision hit exactly
  this and needed an unbounded, USB-pumped wait on a console-power signal. There
  is no such signal wired here: PicoPAC consumes GP0-GP27, leaving only GP28/GP29
  on the purple clone, and pin D (+5 V) is not routed to either.
- **A licence from Robin Edwards** for the A8PicoCart-derived files. See
  `PROVENANCE.md`; aotta's grant does not and cannot cover them.
