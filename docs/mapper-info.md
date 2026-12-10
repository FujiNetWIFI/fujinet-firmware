# Mapper information

What mapper information is, where the ESP32 works it out, and how it reaches the cartridge's Pico.

## What a mapper is

A cartridge ROM can be bigger than the address space the console gives it. A 128K ROM can't sit in
a 16K slot, so cartridges use **bank switching**: the ROM is cut into pieces called banks, and the
game writes a number to a special address to choose which bank shows up in the slot.

The companion MCU on the cart (the Pico, called the **DBC** in the code) pretends to be that
cartridge. To do it, it needs to know the cartridge's wiring:

- Where in the address space does ROM show up? (a **window**)
- Which address does the game write to switch banks? (a **register**)
- Does the same ROM show up at more than one address? (a **mirror**)

That description is the **mapper information**.

### The pieces

Every mapper is described with only these:

| Name | Fields | Meaning |
|---|---|---|
| Window | `regBase`, `regTop`, `windowBase`, `windowTop` | Addresses `windowBase` up to `windowTop` show one bank. Writing to an address from `regBase` up to `regTop` picks which bank. If `regBase == regTop`, there's no register and the bank never changes. |
| Mirror | `mirrorBase`, `mirrorTop`, `source` | Addresses `mirrorBase` up to `mirrorTop` show the same thing as the range starting at `source`. |
| Layout | a list of windows and a list of mirrors | The full description of one cartridge. |

These are the `MapperWindow`, `MapperMirror`, and `MapperLayout` structs in
[`lib/media/rom/ROMMedia.h`](../lib/media/rom/ROMMedia.h). All addresses are plain numbers, and an
end address is one past the last address, so a window to the top of a 64K space ends at `0x10000`.

### A worked example

MSX "ASCII16" carts have two 16K windows. Writing to `0x6000` picks the bank for the lower one, and
writing to `0x7000` picks the bank for the upper one:

```cpp
{0x6000, 0x6800, 0x4000, 0x8000},   // register 6000-67FF, window 4000-7FFF
{0x7000, 0x7800, 0x8000, 0xC000},   // register 7000-77FF, window 8000-BFFF
```

This is `ASCII16_WINDOWS` in `lib/media/rom/MSXROM.cpp`. The register range is 2K wide because the
cart doesn't decode every address line, so a write anywhere in it counts.

## Who determines it: the ROM media class

The ESP32 works the mapper out, and the Pico obeys. The ROM media class for a format is the one
place that knows how. Each is a subclass of `ROMMedia` in
[`lib/media/rom/`](../lib/media/rom/), and each may override one virtual:

```cpp
virtual MapperInfo mapperInfo() { return std::monostate(); }
```

`MapperInfo` is a `std::variant` with three possible answers:

| It holds | Meaning |
|---|---|
| `std::monostate` | This format has no mapper to send. The default. |
| `MapperLayout` | Windows and mirrors. The way to do it. |
| `std::pmr::vector<uint8_t>` | Raw bytes of a `.cfg` file, forwarded as is. Legacy, for the game console carts that parse it themselves. |

How a class decides is up to the format. It has the file name, the header, and the size. It can
also look for a sibling file, one with the same name but a different extension in the same
folder, with `Media::findSibling()`, and read it with
`Media::contentsOfHostFile()`, and look the ROM up in whatever database it wants:

- `CoCoCartROM::mapperInfo()` picks a layout from the image size.
- `MSXROM::mapperInfo()` looks the ROM up in a database, then returns the matching layout.

### Why here and not on the Pico?

Every console and every mapper has its own rules. The ESP32 has the memory and the filesystem to
work them out, while the Pico has very little RAM and a bus loop on a tight time budget. Detection
on the Pico can't be shared between consoles and ends up hardcoded into each cart's firmware, so
a new mapper means editing every cart. Done in the media class, a new mapper is one small
subclass change, and nothing else is touched. That's the open/closed rule from `CONTRIBUTING.md`.

`Cartridge`, the bus, and the Pico's command handling are the same for every mapper.

### Checklist: adding a mapper

1. Find or write the `ROMMedia` subclass for the format in `lib/media/rom/`.
2. Override `mapperInfo()`. Work out the layout from the file (size, header, name, database).
3. Return a `MapperLayout` with the windows, and mirrors if the hardware has them.
4. Add a test in `tests/RS232ROMMountTests.cpp` or `tests/DrivewireROMMountTests.cpp` that checks
   the windows and mirrors sent.
5. Don't change `Cartridge`, and don't add detection on the Pico.

## Under the hood: getting it to the Pico

`Cartridge::mount()` in [`lib/device/Cartridge/Cartridge.cpp`](../lib/device/Cartridge/Cartridge.cpp)
pushes a mounted ROM to `FUJI_DEVICEID::DBC`. It calls `mapperInfo()` on the media object and
doesn't care which format it is:

- A `MapperLayout` is sent after the image, as the commands below.
- A `.cfg` byte vector is sent before the image, the legacy way (see the end of this document).
- A `std::monostate` sends nothing.

### The commands

The command IDs are in `include/fujiCommandID.h`:

| Command | Char | Parameters | Data | What it does |
|---|---|---|---|---|
| `DBC_SEGMENT_OPEN` | `O` | segment (u16) | legacy struct | Start filling a 16K segment of the Pico's ROM buffer. |
| `DBC_SEGMENT_WRITE` | `W` | none | up to 512 bytes of ROM | Append data. It runs on into the next segment. |
| `DBC_MAPPER_SET_INFO` | `I` | none | none | **Clear** every window and mirror. Always the first mapper command. |
| `DBC_MAPPER_ADD_WINDOW` | `A` | `regBase`, `regTop`, `windowBase`, `windowTop` (u32 each) | none | Add one window. |
| `DBC_MAPPER_ADD_MIRROR` | `M` | `mirrorBase`, `mirrorTop`, `source` (u32 each) | none | Add one mirror. |
| `DBC_SEGMENT_CLOSE` | `C` | none | none | The ROM is complete. The Pico counts banks and gets ready. |

Every command is answered with `FUJI_ACK` or something else. `Cartridge::send()` treats anything
but `FUJI_ACK` as an error.

### The order matters

For a ROM whose `mapperInfo()` returns a `MapperLayout`, the sequence is:

```
SEGMENT_OPEN   (segment 0)
SEGMENT_WRITE  x N          <- the whole ROM, 512 bytes at a time
MAPPER_SET_INFO             <- reset the mapper
MAPPER_ADD_WINDOW x each window
MAPPER_ADD_MIRROR x each mirror
SEGMENT_CLOSE
```

The tests in `tests/RS232ROMMountTests.cpp` and `tests/DrivewireROMMountTests.cpp` assert this
order.

Two rules sit behind it:

1. **Reset first.** `SET_INFO` with no data means "forget everything", so a second ROM mounted
   later can't inherit the last one's windows.
2. **Layout before CLOSE.** At CLOSE the Pico works out how many banks the ROM has from the ROM size
   and the window size. If the windows haven't arrived yet, it counts wrong. This is the comment
   above `pushMapperLayout()`.

CLOSE is sent even when something failed, so the Pico is never left with a segment open. After a
failure it carries one data byte, `0x01`, which tells the old game console carts not to activate
the ROM.

### What the Pico does with it

Briefly, so you can reason about what the media class must return. See `pico/fujiversal/Mapper.h`:

- It has a limited number of windows and mirrors. Sending more makes `ADD_WINDOW` or `ADD_MIRROR`
  return an error.
- All windows must be the same size, and a power of two. It takes the size from the first, and
  rejects one that is too small.
- The number of windows should be a power of two.
- At first, the lowest window shows bank 0, the next one up shows bank 1, and so on.
- When the game writes a value to an address in a window's register range, the window switches to
  the bank with that number, counting from 0. A number past the last bank wraps around, so a ROM
  with 8 banks (numbered 0 to 7) selects bank 0 when 8 is written and bank 1 when 9 is written.
- A window can sit above `0xFFFF`. `CoCoCartROM` does this on purpose, with a mirror pointing at it
  so the CPU sees it lower down.

## Legacy: the game console carts

Atari 2600, 5200, 7800, Coleco, Sega Master System, and Intellivision carts predate these commands.
They don't read packet parameters, and they work like this instead:

- Their mapper info is a `.cfg` file, which their formats read through `LegacyROMMedia`. The
  ESP32 sends it as a separate transfer first (`pushMapperInfo()`), using `OPEN`, `WRITE`, and
  `CLOSE` with a flag in `OPEN`'s data saying "this is mapper info, not a ROM".
- They activate the ROM when the image's `CLOSE` arrives, which is why the `.cfg` has to go first.
- A 2600 image with no `.cfg` beside it gets a `mapper=` line from `Atari2600ROM`, which reads the
  board off the image's code as MAME does. An F6 or F4 game that keeps the cart's mailbox in its last
  bank carries `FUJIF6` or `FUJIF4` at `$1F10` of that bank, and is named `F6FN`, `F4FN`, `F6SCFN` or
  `F4SCFN`.

That's why `Cartridge.cpp` has `ConsoleCartOpenData` and several comments starting "Legacy:". Don't
copy that pattern into new code. Issues #2319, #2320, and #2324 track replacing it, and when
they're done these carts will take layouts like everyone else.
