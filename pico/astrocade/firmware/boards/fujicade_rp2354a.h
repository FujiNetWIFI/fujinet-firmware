/* fujicade_rp2354a.h -- board header for the FujiNet-Astrocade Rev0 cartridge.
 * The bus pin map is in include/astrocade_cart.h; nothing here may claim a GPIO.
 */

#ifndef FUJICADE_RP2354A_H
#define FUJICADE_RP2354A_H

pico_board_cmake_set(PICO_PLATFORM, rp2350)

// for board detection
#define FUJICADE 1
#define FUJICADE_RP2354A 1

// --- RP2350 VARIANT ---
#define PICO_RP2350A 1

// --- LED ---
// The activity LED is on GPIO25, as on the Pico.
#define PICO_DEFAULT_LED_PIN 25

// --- FLASH ---
// 2 MB stacked in the package; fuji_store.h keeps the top 512K for the flash store.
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

// --- PADS ---
// Pulls off on every bus pin: RP2350 pads reset with pull-downs on, and erratum RP2350-E9
// makes a pulled-down input latch near 2 V.
#define FUJI_BUS_PULLS_OFF 1

// --- CONSOLE POWER ---
// The cart runs on USB with the console off, when the console's unpowered inputs can hold
// Enable low: core1 serves only while VSENSE says the console is on.
#define FUJICADE_VSENSE 1

// --- CLOCK ---
// As the stock-Pico board: ~80 ns per bus-loop iteration against the Z80's ~1 us Enable.
#define FUJI_SYS_CLOCK_KHZ 250000
#define FUJI_VREG_VOLTAGE  VREG_VOLTAGE_1_15

#endif
