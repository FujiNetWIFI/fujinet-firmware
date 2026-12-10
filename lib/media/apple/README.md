# lib/media/apple

Apple II media types and the Disk II image formats for `BUILD_APPLE`.

## How it fits
- `discover_mediatype()` by name maps HDV and PO to `MEDIATYPE_PO`, DO to `MEDIATYPE_DO`, and 2MG,
  WOZ and DSK to their own types; directory entries use it. At mount, the overload taking the file
  picks `MEDIATYPE_2MG` for any image that starts with `2IMG`, and otherwise the given type or the
  name's, with `discover_dsk_mediatype()` settling DSK. `iwmDisk2` in
  [lib/device/iwm/](../../device/iwm/) chooses the subclass; `iwmDisk` mounts
  [lib/media/disk/](../disk/)`Apple2MG` instead.
- DSK, DO and PO tracks are GCR-encoded by `AppleGCRCodec` in [lib/media/disk/](../disk/).
  The bus hands the disk bytes the computer wrote to the media, and `MediaTypeDSK` finds and
  decodes the sector in them.
- Included by [lib/media/media.h](../media.h) under `BUILD_APPLE`.

## Build
ESP: globbed by `src/CMakeLists.txt`, compiled only under `BUILD_APPLE`. PC: `FUJINET_TARGET=APPLE`
lists every file.
