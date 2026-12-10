# lib/device/FujiDiskDrive

The shared base for every bus's disk drive, and the contract code outside the drive uses to ask
about it.

## How it works

- Every drive takes the same `mount()` arguments, so shared code mounts any of them.
- `isMounted()` is the authority on whether the drive has an image mounted. Ask the drive, not a
  `fujiDisk` slot or a cached file handle.
- A drive owns its mounted image as a `unique_ptr` in `_media` and resets it once nothing is
  mounted. Each bus header in [lib/bus/](../../bus/) names the type as `DiskDriveMedia`: a
  `BlockMedia` from [lib/media/disk/](../../media/disk/) on the buses converted to it, the legacy
  `MediaType` on the rest. iwm names `DiskMedia`, because its SmartPort drive holds blocks and
  its Disk II drive tracks. A drive whose mounted state isn't just `_media` overrides
  `isMounted()`.
- `FujiDiskDrive` derives from `DiskDriveBase`, which each bus header in [lib/bus/](../../bus/)
  names: `virtualDevice` on most buses, `drivewireDevice` on DriveWire, `IECFileDevice` on IEC.
  Its constructors are the base's.

Subclasses: `sioDisk`, `iwmDisk` (and `iwmDisk2`), `drivewireDisk`, `rs232Disk`, `adamDisk`,
`lynxDisk`, `iecDrive`, `macFloppy`, `cx16Disk`, `rc2014Disk`, and `s100spiDisk`, each in its bus
directory under [lib/device/](../).

## How it fits

- Every `DISK_DEVICE` selected by `lib/device/disk.h` is a `FujiDiskDrive`.
- Covered by the `no_build_ifdefs_in_fujidevice` ctest.

## Build

Header only; reaches every ESP and PC target through the per-bus disk headers that include it.
