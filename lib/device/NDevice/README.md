# lib/device/NDevice

The shared N: network device. A host program opens a URL on an N: unit, and `NDevice` turns the
`NET_*` commands into calls on a `NetworkProtocol` adapter, optionally through a parser that lets
an 8-bit program query one value out of a JSON, XML or HTML document.

## How it works

- `processCommand()` and `recognizesCommand()` look the command up in `dispatch_table`, which
  covers open, close, read, write, status, the parser and query commands, translation and EOL,
  seek and tell, prefix handling, the filesystem operations (rename, delete, lock, mkdir, ...) and
  the TCP server commands.
- `NET_OPEN` parses the URL with `PeoplesUrlParser` and asks
  `NetworkProtocolFactory::createProtocol()` in [lib/network-protocol/](../../network-protocol/)
  for the adapter matching the scheme. The adapter owns the receive, transmit and special buffers.
- `NET_SET_PARSER` swaps the `NParser`; with no parser set, reads and writes pass straight through
  to the protocol. After a query, a document parser parses that query's value and keeps the old
  parser as its outer one; choosing the outer parser's kind again restores it.
- `NResponseBuffer` holds what a query produced, with a read cursor. While it holds a response,
  READ, STATUS, SEEK and TELL serve it instead of the network stream; OPEN, CLOSE, PARSE and
  `NET_SET_PARSER` clear it. A query replaces the previous response.
- `NET_TRANSFORM` converts the held response, or the rest of the stream if there is none, into a
  new response. aux1 picks the `NTransform` mode and aux2 its option; the one mode, `TEXT`,
  converts UTF-8 to the text encoding aux2 names (0 is the bus's own).
- Platform differences are the `fujidev_*` virtuals (`fujidev_read`, `fujidev_write`,
  `fujidev_status`, `fujidev_set_prefix`, `fujidev_get_prefix`, `fujidev_set_query`,
  `fujidev_set_parser`, `fujidev_seek`, `fujidev_tell`, `fujidev_transform`) and `dir_long_width()`.

Subclasses: `sioNetwork`, `iwmNetwork`, `drivewireNetwork`, `rs232Network`, `adamNetwork`,
`lynxNetwork` and `iecNetwork`, each in its bus directory under [lib/device/](../). The legacy
`H89Network`, `rc2014Network` and `s100spiNetwork` predate this class and do not use it.

## How it fits

- Instantiated per unit by each platform's `<bus>Fuji::setup()` (or lazily by the DriveWire bus)
  and registered on `SYSTEM_BUS` with a `NETWORK` device ID.
- Query flags shared with the parsers live in [lib/fntext/](../../fntext/).
- `tests/sioNetwork-DSTATS-test.cpp` and `tests/NQueryOutputModeTests.cpp` drive the command
  handlers on the host; the `no_build_ifdefs_in_fujidevice` ctest also covers this directory.

## Build

Compiled into every ESP target and every PC target; like `fujiDevice` it needs the active bus to
define `FUJI_COMMAND_PACKET`.
