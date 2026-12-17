# lib/http

The FujiNet web UI and REST API, served by `esp_http_server` on the ESP32 and by mongoose on
FujiNet-PC, plus the outbound HTTP client each build uses.

## How it fits
- Started from `src/main.cpp`; the PC main loop also calls `fnHTTPD.service()`.
- Pages come from the www directory on `fsFlash`, which is the image generated from
  [data/webui/](../../data/webui/).
- Reads and writes `Config` from [lib/config/](../config/), and uses `fnPassword`, `fnSystem`,
  `fnWiFi`, `fnSDFAT`, `SYSTEM_BUS.theFuji` and the printer list.
- Consumers pick a client with a macro: `HTTP_CLIENT_CLASS` in [lib/FileSystem/](../FileSystem/),
  `GDRIVE_HTTP_CLIENT` and `GCAL_HTTP_CLIENT_CLASS` in
  [lib/network-protocol/](../network-protocol/).

## Build
ESP: globbed by `src/CMakeLists.txt` into every target; `mgHttpService.cpp` and `mgHttpClient.cpp`
compile to nothing. PC: `fujinet_pc.cmake` lists everything except `httpService.cpp`,
`fnHttpClient.cpp` and `webdav/`.

## Notes
The two servers have different handler signatures. Logic both need lives in `httpServiceApi`,
`httpServiceBrowse`, `fnSession`, `appKeyManager` and `fileManager` so the two cannot drift.

## Wi-Fi firmware updates

The updater is opt-in for the original 16 MiB ADAM T-Display. Its first USB install
must include the rollback-capable bootloader, dual-slot partition table and
dashboard files. Later updates take an app-only image through an authenticated
dashboard session. The two app slots share LittleFS and keep the SD card intact.

To test with the 16 MiB T-Display board profile, select
`fujinet_partitions_adam_ttgo_16MB.csv` in the build and SDK configuration, set
`CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE=y`, and add the compile and linker flags
`-D FN_TTGO16_OTA` and `-Wl,-u,fn_ttgo16_ota_marker`. Render the dashboard
with `FUJINET_BUILD_BOARD=fujinet-adam-ttgo-ota`. Stock profiles leave the
endpoint and panel disabled.

OTA builds share a password record identity across compatible app images, so a
restart into either slot keeps the dashboard protected. ESP-IDF validates the
image and the service checks a target marker for compatibility.
