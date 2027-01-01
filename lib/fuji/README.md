# lib/fuji

The host-slot and media-slot model the CONFIG program manipulates: a host slot binds a name to
a `FileSystem`, and a media slot names the host and file an image comes from. Neither holds a
device.

## How it fits
- `fujiDevice` in [lib/device/fujiDevice/](../device/fujiDevice/) owns the `_fnHosts` and
  `_mediaConfig` arrays, plus the drive each media slot mounts into. It syncs the slots with
  `Config` in `populate_slots_from_config()` and `populate_config_from_slots()`.
- Mounting an image runs `fujicore_mount_disk_image_success()`: `fujiHost::fnfile_open()`, then
  the drive's `mount()`, which picks a `MediaType` by file extension and
  owns the handle only if the mount succeeds; the slot keeps no handle.
- Backends come from [lib/FileSystem/](../FileSystem/). `fujiDevice` gives each host slot the
  `AFPClient` an `afp://` host needs.

## Build
ESP: globbed by `src/CMakeLists.txt` into every target. PC: the files are listed in
`fujinet_pc.cmake` for every target.
