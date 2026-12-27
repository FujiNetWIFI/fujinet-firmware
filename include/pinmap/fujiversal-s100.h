#ifdef PINMAP_FUJIVERSAL_S100

// S-100 bus (Altair 8800, IMSAI 8080): FujiNet-S100 Rev0 (fujinet-hardware
// S-100/FujiNet-S100-Rev0), an ESP32-S3-WROOM-1-N16R8 beside the RP2354B that answers the
// bus (pico/s100). The pins below are as the Rev0 board routes them.
// The S3 is the USB *host* on the RP's link, as for the other fujiversal boards.
//
// Deliberately no PIN_UART1_RX/PIN_UART2_RX: their absence is what selects
// the USB transport in lib/bus/rs232/rs232.h rather than a wired UART.

// A is the S3's BOOT button. B is unused for now: RS232 builds disable it. Both pull to
// ground.
#define PIN_BUTTON_A            GPIO_NUM_0
#define PIN_BUTTON_B            GPIO_NUM_14
#define PIN_BUTTON_C            GPIO_NUM_NC

// Two plain LEDs, lit when low. The LED code drives the WS2812 below in place of
// them, so they are only held off.
#define PIN_LED_BT              GPIO_NUM_NC
#define PIN_LED_BUS             GPIO_NUM_1
#define PIN_LED_WIFI            GPIO_NUM_2

// WS2812B-2020 used as a single combined status light:
// white = WiFi up, fast orange flicker = bus activity
#define PIN_LED_STRIP           GPIO_NUM_48
#define LED_STRIP_COUNT         1
#define LED_STRIP_STATUS_LIGHT          // WS2812 acts as a combined status light
#define LED_BUS_FLICKER_US      30000   // bus LED flickers (hard-drive activity style)

// 10k pull-up, low with a card in. Pulling the card reboots the S3; inserting one mounts it.
#define PIN_CARD_DETECT         GPIO_NUM_42
#define PIN_CARD_DETECT_FIX     GPIO_NUM_NC
#define PIN_SD_HOST_CS          GPIO_NUM_41
#define PIN_SD_HOST_SCK         GPIO_NUM_39
#define PIN_SD_HOST_MISO        GPIO_NUM_40
#define PIN_SD_HOST_MOSI        GPIO_NUM_38

// The S3's own flashing/monitor UART, not the RP2354B link -- that is
// native USB on the S3's host pins and has no GPIO of its own.
#define PIN_UART0_RX            GPIO_NUM_44
#define PIN_UART0_TX            GPIO_NUM_43

// To the RP's RUN and QSPI_SS (BOOTSEL) through 1k each, both pulled up 10k:
// driven low to assert, input when idle. Same pins as fujiversal-trs80m1.
#define PIN_RP2040_RUN          GPIO_NUM_4
#define PIN_RP2040_BOOTSEL      GPIO_NUM_5

// USB device filter for the RP2354B. VID-only: 0xCafe is TinyUSB's default
// and what the fujis100 firmware enumerates as; the PID varies with the
// compiled interface set. Rejects the RP2354B sitting in BOOTSEL, which
// enumerates as VID 0x2E8A.
#define FN_USB_EXPECTED_VID     0xCafe

#endif /* PINMAP_FUJIVERSAL_S100 */
