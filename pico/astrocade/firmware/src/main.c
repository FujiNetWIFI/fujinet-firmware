/* main.c -- FujiNet Astrocade cartridge firmware.
 *
 * core1 serves the cartridge bus; core0 runs the USB CDC link to the ESP32-S3
 * and the mailbox service. core1 swaps in a game on the client's armed
 * FN_HOT_SWAP read, so nothing here waits on it.
 */

#include "pico/stdlib.h"
#include "pico/multicore.h"
#include "tusb.h"

#include "fuji_clock.h"
#include "astrocade_cart.h"
#include "fujiboot.h"
#include "fujinet.h"

int main(void)
{
    fuji_clock_init();

    gpio_init_mask(BUS_GPIO_MASK | VSENSE_MASK);
    gpio_set_dir_in_masked(BUS_GPIO_MASK | VSENSE_MASK);
#ifdef FUJI_BUS_PULLS_OFF
    for (unsigned pin = 0; pin <= VSENSE_PIN; pin++)
        if ((BUS_GPIO_MASK | VSENSE_MASK) & (1u << pin))
            gpio_disable_pulls(pin);
#endif
    gpio_init(PICO_DEFAULT_LED_PIN);
    gpio_set_dir(PICO_DEFAULT_LED_PIN, true);
    gpio_put(PICO_DEFAULT_LED_PIN, true);

    fuji_config_boot();
    multicore_launch_core1(astrocade_core1_main);

    tusb_init();
    for (;;) {
        tud_task();
        fuji_mailbox_service();
    }
    return 0;
}
