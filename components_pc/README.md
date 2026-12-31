# components_pc

Vendored libraries used only by the FujiNet-PC host build. The ESP32 build takes its equivalents
from [components/](../components/) and ESP-IDF.

## Layout
| Component | Upstream and version | License | How it is built | Consumer |
|---|---|---|---|---|
| `cJSON` | cJSON 1.7.18 | MIT | `add_subdirectory`; links `cjson` and `cjson_utils` | `lib/fnjson`, `lib/http` |
| `doctest` | doctest 2.4.12, single header | MIT | include path only | [tests/](../tests/) |
| `libnfs` | libnfs 16.2.0, modified locally: `nfs_read()` moves the file position after a read of the server's maximum size or more | LGPL-2.1 | `add_subdirectory` | `lib/FileSystem/fnFsNFS.cpp` |
| `libsmb2` | libsmb2, modified locally: `smb2_connect_async()` clears what a failed connect left behind, `smb2_rename()` replaces an existing target, delete and mkdir close without asking for attributes, and upstream's fixes for `smb2_rmdir()` on a directory that is not empty or on a file, `smb2_close()` on a failed connection and the `smb2_parse_url()` and `smb2_connect_share()` leaks | LGPL-2.1 | `add_subdirectory` | `lib/FileSystem/fnFsSMB.cpp`, `lib/network-protocol/SMB.cpp` |
| `libssh` | libssh 0.11.3, full upstream tree | LGPL-2.1 | `add_subdirectory` | `lib/network-protocol/SSH.h`, `lib/network-protocol/SFTP.h`, `lib/network-protocol/SSHCopyId.cpp` |
| `miniaudio` | miniaudio 0.11.22 | public domain or MIT-0 | included directly by `lib/sam/samlib.cpp` | SAM speech output |
| `miniz` | miniz 11.0.2 (`miniz.c`, `miniz.h`, `LICENSE`), unmodified | MIT | static library `miniz_fn`, with everything but tinfl compiled out by `MINIZ_NO_*` | `lib/image` |
| `mongoose` | Mongoose 7.20, modified locally: `mg_resolve()` looks up hostnames with the system resolver instead of sending them to 8.8.8.8, and `mg_tls_send()` caps each write at one TLS record so a throttled write does not drop the remainder | GPL-2.0 (dual-licensed upstream) | `mongoose/mongoose.c` compiled into the executable with `MG_TLS` set to mbedTLS | `lib/http/mgHttpService.cpp`, `lib/http/mgHttpClient.cpp`, `lib/network-protocol/mgWebSocketClient.cpp`, `lib/tcpip/fnTcpClientSecure.cpp` |
| `tjpgd` | TJpgDec R0.01b (`tjpgd.c`, `tjpgd.h`, `integer.h`); `integer.h` has the typedef fix for 64-bit hosts | ChaN's permissive license (in `tjpgd.c`) | static library `tjpgd_fn` | `lib/image` |

## How it fits
- `fujinet_pc.cmake` adds the include paths and subdirectories above and links the results into the
  `fujinet` executable; its mbedTLS probe exists because Mongoose's TLS backend needs mbedTLS 3.x
  headers.
- The ESP32 build never sees this directory: ESP-IDF supplies cJSON, TLS and the HTTP server, and
  [components/](../components/) supplies libnfs, libsmb2 and libssh.
