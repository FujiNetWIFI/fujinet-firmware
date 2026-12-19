/* FujiNet Hardware Pin Mapping */
#ifdef PINMAP_ATARIV1

/* SD Card */
#define PIN_CARD_DETECT         GPIO_NUM_12 // fnSystem.h

/* Buttons */
#define PIN_BUTTON_B            GPIO_NUM_34

/* LEDs */
#define PIN_LED_BUS             GPIO_NUM_4

/* Classic DAC wired to SIO AUDIO IN on audio-equipped v1 boards. */
#define FN_CLASSIC_ATARI_AUDIO_GPIO GPIO_NUM_25

#include "atari-common.h"
#include "common.h"

#endif /* PINMAP_ATARIV1 */
