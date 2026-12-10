/* vcs_bus.h -- what core1's bus loops share beyond the pins: vcs_cart.c's and vcs_hybrid.c's.
 * Needs the pico-sdk, so not in vcs_pins.h, which fuji_cart.c's host test builds on stubs.
 */

#ifndef VCS_BUS_H
#define VCS_BUS_H

#include "pico/stdlib.h"

#include "vcs_pins.h"

/* The byte a store left on the bus: sample while the address holds, keep the second-to-last. */
static __force_inline uint8_t vcs_sample_store(uint32_t addr)
{
    uint8_t data = 0, dprev = 0;

    while (ADDR_IN == addr) {
        dprev = data;
        data = (uint8_t)DATA_IN;
    }
    return dprev;
}

#endif /* VCS_BUS_H */
