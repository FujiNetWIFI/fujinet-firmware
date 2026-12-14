# TTGO T-Display for Coleco ADAM

This build uses the original ESP32 LilyGO TTGO T-Display with an ST7789 LCD,
a 6P6C ADAMnet jack and a 3.3 V SPI microSD reader.

## Wiring

![Direct ADAMnet jack and 3.3 V microSD wiring](wiring.svg)

Use the jack's numbered terminals and check the ADAMnet cable for continuity
before powering the boards. Keep the jack's 5 V supply separate from local
power. The direct-jack reference circuit is adapted from published ADAMnet
hardware and awaits a bench test on this layout.
[FujiNet ADAM schematic](https://github.com/FujiNetWIFI/fujinet-hardware/blob/master/Coleco-ADAM/ADAM-FujiNet-v1.0/ADAM-FujiNet-v1.0_schematic.jpg)
· [ADAMnet cable mapping](https://github.com/djtersteegc/fujinet-adam-hardware/blob/main/fujinet-adam-devkit-smd/README.md)
· [LilyGO pin diagram](https://wiki.lilygo.cc/products/t-display-series/t-display/#pin-diagram)

[Mounted breadboard layout](breadboard.svg) for a straight-through 6P6C male
pigtail plugged directly into the ADAM. On that pigtail, terminal 6 is DATA and
terminal 5 is RESET. The schematic above uses the device-side jack numbering
for a crossover cable.

Connect microSD MISO to GPIO15 at A6, the upper header pin marked 15 between
13 and 2 with USB-C on the left. If the reader holds this pin low at reset,
the ESP32 ROM boot messages are suppressed.
[ESP32 boot pins](https://docs.espressif.com/projects/esptool/en/latest/esp32/advanced-topics/boot-mode-selection.html#other-pins)

For the external ADAMnet activity LED, connect the anode to 3V3 through a
330 Ω resistor and the cathode to GPIO27 (J3 on the breadboard). The LED
lights when GPIO27 goes low.

## Build and use

Choose the PlatformIO board that matches the flash chip.

| Flash | Board |
| --- | --- |
| 16 MiB | `fujinet-adam-ttgo` |
| 4 MiB | `fujinet-adam-ttgo-4mb` |

Follow the standard [FujiNet build and flash instructions](../../CONTRIBUTING.md)
to build the firmware and LittleFS image. Use USB for the first installation.
Hold the GPIO35 button to request a one-time boot into CONFIG.

## Display

![Firmware-rendered TTGO status display showing Wi-Fi, SD and disk slots D1 through D4](status-display.png)

The screenshot comes from the firmware's display renderer with example disks.
The screen shows ADAMnet readiness, the Wi-Fi address, SD state and the four
disk slots. The dot shows disk activity.
