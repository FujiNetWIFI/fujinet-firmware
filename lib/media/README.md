# lib/media

Disk, tape and ROM image formats, one directory per platform. A media class knows how to read and
write sectors or blocks of one file format; it knows nothing about the bus (a ctest fails any
`SYSTEM_BUS` reference under this directory) and reaches files only through `fnio` or `FILE`.

## Platforms

There is no shared `MediaType` base class. Each directory declares its own `MediaType` and
`mediatype_t` enum, with a `mount()`, `read()`, `write()`, `status()` family shaped for that
bus (sector or block, `fnFile` or `FILE`) and a static `discover_mediatype(filename)` that maps a
file extension to the enum. ADAM (`BUILD_ADAM`), Apple II (`BUILD_APPLE`), CoCo
(`BUILD_COCO`), Lynx (`BUILD_LYNX`), and RS232 (`BUILD_RS232`) have no directory here: their
disk formats are in [disk/](disk/) and their cartridges in [rom/](rom/).

| Directory | Platform | Base header | Formats | ESP | PC |
|---|---|---|---|---|---|
| [atari/](atari/) | `BUILD_ATARI` | `atari/diskType.h` | ATR, XEX (COM, BIN), and ATX as adapters over [disk/](disk/) `ATRMedia`, `XEXMedia`, and `ATXMedia`; CAS and WAV tape | yes | yes |
| [mac/](mac/) | `BUILD_MAC` | `mac/mediaType.h` | StuffIt archives (disk images are in [disk/](disk/)) | yes | no |
| [cbm/](cbm/) | `BUILD_IEC` | `cbm/mediaType.h` | type detection only; images are handled by `lib/meatloaf` | yes | no |
| [cx16/](cx16/) | `BUILD_CX16` | `cx16/mediaType.h` | none | legacy | no |
| [rc2014/](rc2014/) | `BUILD_RC2014` | `rc2014/mediaType.h` | IMG (RomWBW geometries) | legacy | no |
| [s100spi/](s100spi/) | none | `s100spi/mediaType.h` | DSK | unreachable: `media.h` includes nothing for `BUILD_S100` | no |

## How it fits

- A disk drive's `mount()` in [lib/device/](../device/) opens the file through its
  `MediaFormats` list, or on a platform in the table calls `discover_mediatype()` and
  instantiates the matching subclass; `fujiDevice::fujicore_mount_disk_image_success()` in
  [lib/device/fujiDevice/](../device/fujiDevice/) drives that from a `FujiMediaConfig` slot.
- The file handle comes from `fujiHost::fnfile_open()` in [lib/fuji/](../fuji/), so a media
  class works the same over SD, TNFS, SMB, NFS, FTP or HTTP.
- Big buffers (ATX tracks, directory caches, IMD images) use `PSRAMAllocator` or
  `PSRAMMemoryResource` from [include/](../../include/) on the ESP32.

## Build

ESP: `src/CMakeLists.txt` globs `lib/media/*.cpp` and `lib/media/**/*.cpp` into every target;
each platform file guards itself with `#ifdef BUILD_*`. `IMDImage.cpp` and
`disk/AppleGCRCodec.cpp` are unguarded. PC: `fujinet_pc.cmake` compiles `IMDImage` for every
target and one platform directory per `FUJINET_TARGET`. `tests/` covers `IMDImage`, the
formats in `disk/`, `AppleGCRCodec`, and the Atari cassette helpers.

## Notes

- `IMDImage` uses only the standard library so a host tool can copy it, and is deliberately not a
  `Media`; `disk/IMDDisk` adapts it.
- `disk/MSXDiskImage` formats a new MSX disk from files in `data/fs/msx/`, copied unchanged from
  [Nextor](https://github.com/Konamiman/Nextor) releases; their license, `msx-license.md`, must
  ship with them. `msx-bootsect.bin` is sector 0 of `nextor.dsk` from the Nextor 3.0 tools disk,
  `MSXDOS.SYS` and `COMMAND.COM` are release `msxdossys-v1.03-commandcom-v1.11`, and `NEXTOR.SYS`
  and `COMMAND3.COM` are `commandcom-nextorsys-v3.0`.
