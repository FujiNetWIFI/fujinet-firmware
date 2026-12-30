# lib/http/webdav

The WebDAV server the ESP32 web UI exposes under the dav path, giving desktop file managers access
to the SD card.

## How it fits
- Registered by [httpService.cpp](../httpService.cpp) in [lib/http/](../) with the SD card as its
  root path.
- File access goes through `MFSOwner::File` and `FlashMFile` from [lib/meatloaf/](../../meatloaf/),
  which is why Meatloaf is linked into every ESP build.
- Auth uses `fnPassword` from [lib/config/](../../config/) and `fnSession` from [lib/http/](../).
- `body_capture.*` overrides each connection's recv and send, installed by the `open_fn` in
  [httpService.cpp](../httpService.cpp): `esp_http_server` can't hand a chunked upload, which is what
  macOS sends, to a handler.
- `transfer_worker.*` serves one big upload or download at a time as a `BackgroundJob` from
  [lib/task/](../../task/), so folders still open during a long copy. A request that would change
  the file it is moving waits for it. When memory is short the transfer runs on the server's own
  task.
- Unrelated to [lib/webdav/](../../webdav/), which holds client-side listing parsers.

## Build
ESP only: globbed by `src/CMakeLists.txt` (the `lib/http` glob is recursive) into every target;
`handler.cpp` compiles to nothing under `MIN_CONFIG`. Not listed in `fujinet_pc.cmake`.

## Notes
Ported from the Meatloaf project (GPL-3, Copyright 2020 James Johnston).

- Host tests: `tests/WebDavMethodsTests.cpp`, `tests/WebDavUtilTests.cpp`, and
  `tests/webdav_transfer_test.py`, which runs the server over a fake `esp_http_server`.
- Locks live in memory (`dav_locks.*`) and are gone after a restart.
- `Response` writes to the socket itself, so don't mix it with `httpd_resp_*`.
