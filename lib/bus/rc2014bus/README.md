# lib/bus/rc2014bus

RC2014 bus over SPI for `BUILD_RC2014` with `RC2014_BUS_SPI`: a FIFO-buffered, interrupt-polled
transport.

## How it fits
- [lib/bus/bus.h](../bus.h) includes this header for `BUILD_RC2014`. Devices live in
  [lib/device/rc2014/](../../device/rc2014/).

## Build
ESP only. Legacy: it defines no `FUJI_COMMAND_PACKET`, which the shared `fujiDevice` requires
(#1658). Not compiled on PC.
