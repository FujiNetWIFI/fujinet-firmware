# lib/media/apple

Apple II media types for `BUILD_APPLE`.

## How it fits
- `discover_mediatype()` by name maps HDV and PO to `MEDIATYPE_PO`, DO to `MEDIATYPE_DO`, and 2MG,
  WOZ and DSK to their own types; `iwmFuji` uses it for directory entries.
- No drive mounts `MediaTypeWOZ` or `MediaTypeDSK`: both drives in
  [lib/device/iwm/](../../device/iwm/) mount the formats in [lib/media/disk/](../disk/).
- Included by [lib/media/media.h](../media.h) under `BUILD_APPLE`.

## Build
ESP: globbed by `src/CMakeLists.txt`, compiled only under `BUILD_APPLE`. PC: `FUJINET_TARGET=APPLE`
lists every file.
