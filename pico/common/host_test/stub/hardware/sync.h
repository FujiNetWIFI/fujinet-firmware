/* stub/hardware/sync.h -- the interrupt-disable pair and the barrier, no-ops on the host. */
#ifndef STUB_HARDWARE_SYNC_H
#define STUB_HARDWARE_SYNC_H

#include "pico/stdlib.h"

static inline uint32_t save_and_disable_interrupts(void) { return 0; }
static inline void restore_interrupts(uint32_t state) { (void)state; }
static inline void __dmb(void) {}

#endif /* STUB_HARDWARE_SYNC_H */
