#ifdef PINMAP_FUJIVERSAL_ISA

// PC ISA / PCjr side-bus card: the Universal-proto-v1 with its RP2350B (the
// isa_proto_260402 board in pico/fujiversal) on the bus and this ESP32-S3 as
// the USB host on the other end, as for fujiversal-msx. No PIN_UART1_RX or
// PIN_UART2_RX: that selects the USB transport in lib/bus/rs232/rs232.h. No
// RUN/BOOTSEL lines either; the RP2350 is joined only by USB.

#define PIN_BUTTON_A            GPIO_NUM_NC
#define PIN_BUTTON_B            GPIO_NUM_NC
#define PIN_BUTTON_C            GPIO_NUM_NC

#define PIN_LED_BT              GPIO_NUM_NC
#define PIN_LED_BUS             GPIO_NUM_NC
#define PIN_LED_WIFI            GPIO_NUM_NC

// Freenove ESP32-S3 CAM WS2812 as one status light
#define PIN_LED_STRIP           GPIO_NUM_48
#define LED_STRIP_COUNT         1
#define LED_STRIP_STATUS_LIGHT
#define LED_BUS_FLICKER_US      30000

#define PIN_CARD_DETECT         GPIO_NUM_NC
#define PIN_CARD_DETECT_FIX     GPIO_NUM_NC
#define PIN_SD_HOST_CS          GPIO_NUM_41
#define PIN_SD_HOST_SCK         GPIO_NUM_39
#define PIN_SD_HOST_MISO        GPIO_NUM_40
#define PIN_SD_HOST_MOSI        GPIO_NUM_38

#define PIN_UART0_RX            GPIO_NUM_44
#define PIN_UART0_TX            GPIO_NUM_43

// The RP2350's stock pico SDK vendor ID
#define FN_USB_EXPECTED_VID     0x2E8A

#endif /* PINMAP_FUJIVERSAL_ISA */
