# lib/device/FujiDiskDrive

The shared base for every bus's disk drive, and the contract code outside the drive uses to ask
about it.

## How it works

- Every drive takes the same `mount()` arguments and has an `unmount()`, so shared code mounts
  and unmounts any of them.
- Shared code reaches a slot's drive through `fujiDevice::diskDrive()`, which returns a
  `FujiDiskDrive`, so a platform can put a drive of another class in a slot, as iwm does with
  Disk II.
- `isMounted()` is the authority on whether the drive has an image mounted. Ask the drive, not a
  `FujiMediaConfig` slot or a cached file handle.
- A drive owns its mounted image as a `unique_ptr` in `_media` and resets it once nothing is
  mounted. Each bus header in [lib/bus/](../../bus/) names the type as `DiskDriveMedia`: a
  `BlockMedia` from [lib/media/disk/](../../media/disk/) on most buses. The
  Atari names `TrackMedia`, because its drive reads by track. iwm and the Mac
  name `DiskMedia`, because each has a drive that holds blocks and one that
  holds tracks. IEC names `DiskMedia` but leaves `_media` empty, because
  Meatloaf holds its image. A drive whose mounted state isn't just `_media`
  overrides `isMounted()`.
- `FujiDiskDrive` derives from `DiskDriveBase`, which each bus header in [lib/bus/](../../bus/)
  names: `virtualDevice` on most buses, `drivewireDevice` on DriveWire, `IECFileDevice` on IEC.
  Its constructors are the base's.

Subclasses: `sioDisk`, `iwmDisk` (and `iwmDisk2`), `drivewireDisk`, `rs232Disk`, `adamDisk`,
`lynxDisk`, `iecDrive`, `MacHD20` and `macFloppy` (through `MacDiskDrive`),
and `rc2014Disk`, each in its bus directory under [lib/device/](../).

## How it fits

- Every bus's `PlatformDiskDrive` is a `FujiDiskDrive`.
- `PercomBlock` builds an Atari drive's PERCOM block from the mounted image's geometry, for
  the drives that answer PERCOM READ.
- Covered by the `no_build_ifdefs_in_fujidevice` ctest.

## Build

`FujiDiskDrive` is header only and reaches every ESP and PC target through the per-bus disk
headers that include it. ESP compiles `PercomBlock.cpp` for every target; PC lists it in
`fujinet_pc.cmake`.
