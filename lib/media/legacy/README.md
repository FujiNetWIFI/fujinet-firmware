# lib/media/legacy

Disk image code for the platforms that still use their own `MediaType` class and fail to build
(#1658).

## How it fits
- Each directory was written for one bus's disk drive, but nothing includes them, so those drives
  have no `MediaType` until they are converted.
- The other buses' drives open images through the shared classes in
  [lib/media/disk/](../disk/).
- Converting a platform means making each of its formats a `DiskMedia` subclass in `disk/`, then
  deleting its directory here.

## Build
ESP: globbed by `src/CMakeLists.txt`, each file compiled only under its platform's `BUILD_*`,
with a compiler warning that the code is deprecated. PC: not compiled.
