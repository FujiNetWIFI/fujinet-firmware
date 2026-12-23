# tests/http_harness

A stand-in for the HTTP client the N: HTTP and S3 protocols use on a host, so the real
`lib/network-protocol/HTTP.cpp` and `S3.cpp` run without a server.

## How it fits
- Used by `http_protocol_tests` (`tests/HTTPProtocolTests.cpp`), which defines `fake_http` and
  links the real `HTTP.cpp`, `FS.cpp` and `Protocol.cpp` from
  [lib/network-protocol/](../../lib/network-protocol/), with [tcp_harness/](../tcp_harness/)
  for the bus.
- Used the same way by `s3_protocol_tests` (`tests/S3ProtocolTests.cpp`) for the real `S3.cpp`.

## Build
PC only. `tests/CMakeLists.txt` puts this directory first on the include path of
both targets, so this header wins over the real one. Do not add `lib/http` to them.

## Notes
What it does not verify: mongoose, `fnHttpClient` on ESP32, sockets, TLS, redirects or
response headers.
