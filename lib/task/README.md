# lib/task

Ways to run long work without holding up the rest: `BackgroundJob`, a one-shot thread for every
build, and `fnTask`, a cooperative task framework for FujiNet-PC, where there is no FreeRTOS to hand
long-running work to.

## How it fits
- `BackgroundJob` serves the image converter in [lib/device/NDevice/](../device/NDevice/) and the
  big WebDAV transfers in [lib/http/webdav/](../http/webdav/).
- `src/main.cpp` calls `taskMgr.service()` once per pass of the PC main loop.
- The only production task is `fnHttpSendFileTask` in `lib/http/mgHttpService.cpp`, which streams
  a file download without blocking the server.

## Build
`BackgroundJob` builds everywhere. `fnTask` and `fnTaskManager` are PC only: both sources are
wrapped in `#ifndef ESP_PLATFORM`, so the ESP glob compiles them to nothing.
