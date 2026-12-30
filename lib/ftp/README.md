# lib/ftp

An FTP client: a control connection plus a data connection per transfer, in active (`PORT`) or
passive (`PASV`, `EPSV`) mode. With `ftps://` both use TLS.

## How it fits
- Used by `FileSystemFTP` in [lib/FileSystem/](../FileSystem/) for host slots and by the `FTP:`
  adapter in [lib/network-protocol/](../network-protocol/).
- Both connections are an `FtpConnection`: an `fnTcpClient` from [lib/tcpip/](../tcpip/), and an
  `fnTcpClientSecure` once TLS has started. `fnTcpServer` waits for the server in active mode.

## Build
ESP: globbed into every target. PC: every `FUJINET_TARGET`.

## Notes
- `ftps://` asks for TLS with `AUTH TLS`, on port 990 it starts TLS at once. A server that refuses
  TLS for the login or for the data is not used.
- The server's certificate is checked; `?verify=0` turns that off.
- The data connection makes a new TLS session, so a server that insists on reusing the one of the
  control connection refuses transfers.
