# lib/afp

Logs in to AFP servers, attaches volumes and reads and writes files on them through afpfs-ng, sharing each login and attachment between every part of FujiNet that uses it.

## How it fits
- Uses the afpfs-ng library in [components/afpfs-ng/](../../components/afpfs-ng/).
- Used by the `AFP` scheme of the N: device in [lib/network-protocol/](../network-protocol/) and by `afp://` host slots in [lib/FileSystem/](../FileSystem/).
- `fujiDevice` in [lib/device/fujiDevice/](../device/fujiDevice/) owns the one `AFPClient`.

## Build
ESP: `src/CMakeLists.txt` globs `*.c` and `*.cpp` here into every target. PC: `fujinet_pc.cmake` builds `AFPBridge.c` as the `afp_bridge` library and lists the C++ files among `fujinet`'s sources.

## Notes
- `AFPBridge.c` is the only file that may include an afpfs-ng header. On Windows those headers need a compatibility layer that must not reach other code.
- afpfs-ng keeps one login per server and user and logs a server out with its last volume. `AFPSession` counts the holders of each volume so that happens only when the last one closes.
- When the server ends a session or the connection is lost, afpfs-ng unmounts its volumes and frees their open files. `AFPSession::volume()` then returns `nullptr` and an `AFPFile` opened on that attachment refuses further use; a call already in the library at that moment is not protected.
- A read may return fewer bytes than asked for without being at the end of the file; only 0 means the end.
- A volume is read and written without locking the bytes first. Each lock costs two more round trips, and nothing here relies on one.
- A failed login reports its cause: the name did not resolve, the connection failed, or the server refused the login.
- An existing login is reused only when the password matches the one it was made with.
- Whatever starts AFP owns one `AFPClient`, which holds everything the sessions share and must outlive them. afpfs-ng starts once and cannot be stopped, so a second client in the same program cannot log in, even after the first is gone.
- `AFPSession::open` and `close` hold a lock of their `AFPClient` for their whole duration, including the login.
