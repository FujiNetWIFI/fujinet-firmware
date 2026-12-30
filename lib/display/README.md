# lib/display

Animation for an addressable RGB LED strip: an idle pattern, bus activity, transfer progress and
drive errors. ESP only, and only when `ENABLE_DISPLAY` is defined.

## How it fits
- `src/main.cpp` starts a task on CPU0 that draws every frame. The IEC drive in
  [lib/device/iec/](../device/iec/) and the console commands in [lib/console/](../console/) only
  set the state it draws.
- Uses Espressif's `led_strip` component over RMT. The pin is `PIN_LED_RGB` and the number of LEDs
  `RGB_LED_COUNT`, from `include/pinmap.h`; a board without the pin does nothing.
- `fnLedStrip` in [lib/hardware/](../hardware/) is separate: it shows WiFi and bus status on boards
  with `PIN_LED_STRIP`.
- Meatloaf heritage.

## Build
ESP: globbed, but the whole source is under `#ifdef ENABLE_DISPLAY`, which the `fujiloaf-rev0` and
`fujinet-iec-nugget` board inis define. PC: not compiled.
