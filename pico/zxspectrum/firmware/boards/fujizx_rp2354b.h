/* fujizx_rp2354b.h -- board header for the FujiNet ZX Spectrum card. Modeled on the SDK's
 * pimoroni_pico_plus2_rp2350.h: pico2.h hard-defines the A variant, so a B board declares
 * itself. The bus pin map lives in include/zx_card.h; nothing here may claim a GPIO. */
#ifndef FUJIZX_RP2354B_H
#define FUJIZX_RP2354B_H

pico_board_cmake_set(PICO_PLATFORM, rp2350)

// for board detection
#define FUJIZX 1
#define FUJIZX_RP2354B 1

// --- RP2350 VARIANT ---
#define PICO_RP2350A 0

// No default UART, LED, I2C or SPI pins: the bus owns the GPIOs.

// --- FLASH ---
// 2 MB stacked in the package; fuji_store_cfg.h lays out the flash above the firmware.
#define PICO_BOOT_STAGE2_CHOOSE_W25Q080 1
#ifndef PICO_FLASH_SPI_CLKDIV
#define PICO_FLASH_SPI_CLKDIV 2
#endif
pico_board_cmake_set_default(PICO_FLASH_SIZE_BYTES, (2 * 1024 * 1024))
#ifndef PICO_FLASH_SIZE_BYTES
#define PICO_FLASH_SIZE_BYTES (2 * 1024 * 1024)
#endif

pico_board_cmake_set_default(PICO_RP2350_A2_SUPPORTED, 1)
#ifndef PICO_RP2350_A2_SUPPORTED
#define PICO_RP2350_A2_SUPPORTED 1
#endif

// main.c turns the pad pulls off on every bus pin: RP2350 pads reset with pull-downs
// on, and erratum RP2350-E9 makes a pulled-down input latch near 2 V.

// --- CLOCK ---
// A 3.5469 MHz fetch leaves about 300 ns after /MREQ; core1 needs the headroom.
#define FUJI_SYS_CLOCK_KHZ 250000
#define FUJI_VREG_VOLTAGE VREG_VOLTAGE_1_15

#endif
