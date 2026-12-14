#ifdef PINMAP_ADAM_TTGO

// The original ESP32 T-Display, with a separate SPI microSD reader.
#define PIN_TFT_MOSI            GPIO_NUM_19
#define PIN_TFT_SCLK            GPIO_NUM_18
#define PIN_TFT_CS              GPIO_NUM_5
#define PIN_TFT_DC              GPIO_NUM_16
#define PIN_TFT_RESET           GPIO_NUM_23
#define PIN_TFT_BACKLIGHT       GPIO_NUM_4

#define PIN_SD_HOST_MISO        GPIO_NUM_15
#define PIN_SD_HOST_MOSI        GPIO_NUM_13
#define PIN_SD_HOST_SCK         GPIO_NUM_22
#define PIN_SD_HOST_CS          GPIO_NUM_17
#define SD_SPI_MAX_FREQ_KHZ     4000
#define PIN_CARD_DETECT         GPIO_NUM_NC
#define PIN_CARD_DETECT_FIX     GPIO_NUM_NC

#define PIN_UART2_RX            GPIO_NUM_33
#define PIN_UART2_TX            GPIO_NUM_21
#define PIN_ADAMNET_RESET       GPIO_NUM_26

#define PIN_LED_BUS             GPIO_NUM_27
#define LED_BUS_FLICKER_US      30000
#define PIN_LED_WIFI            GPIO_NUM_NC
#define PIN_LED_BT              GPIO_NUM_NC
#define PIN_BUTTON_C            GPIO_NUM_35
#define FN_BUTTON_C_BOOT_CONFIG 1
#define FN_ADAM_SD_CONFIG_PATH   "/FUJINET/CONFIG/autorun.ddp"
#define FN_ADAM_TCP_WIRE_STATUS  1
#define FN_HTTP_STREAM_TEMPLATES 1

#include "atari-common.h"
#include "common.h"

#endif // PINMAP_ADAM_TTGO
