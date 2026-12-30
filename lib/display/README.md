# lib/display

Animation for an addressable RGB LED strip: an idle pattern, bus activity, transfer progress and
drive errors.

## How it fits
- `Display` is the base class and shows nothing. `DisplayLEDs` draws on the strip.
- `src/main.cpp` makes a `DisplayLEDs` on boards with `ENABLE_DISPLAY` and a `Display` on the rest,
  and hands it to the IEC drives in [lib/device/iec/](../device/iec/) and the console in
  [lib/console/](../console/). They call it without knowing which one it is.
- `DisplayLEDs` starts a task on CPU0 that draws every frame. The calls only set the state it draws.
- Uses Espressif's `led_strip` component over RMT. `main.cpp` passes the pin `PIN_LED_RGB` and the
  number of LEDs `RGB_LED_COUNT`, from `include/pinmap.h`; without a pin it does nothing.
- `fnLedStrip` in [lib/hardware/](../hardware/) is separate: it shows WiFi and bus status on boards
  with `PIN_LED_STRIP`.
- Meatloaf heritage.

## Build
ESP: globbed, on every board. The `fujiloaf-rev0` and `fujinet-iec-nugget` board inis define
`ENABLE_DISPLAY`. PC: only `display.h` is used.
