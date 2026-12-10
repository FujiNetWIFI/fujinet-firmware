# tests/printer_stubs

Stand-ins for the bus headers the printer emulators include, so their tests link without a bus.

## How it fits
`epson_printer_tests` puts this directory first on its include path, in place of the `printer.h`
from [lib/device/](../../lib/device/), and builds with no `BUILD_*` macro.

## Build
PC only, through `tests/CMakeLists.txt`.
