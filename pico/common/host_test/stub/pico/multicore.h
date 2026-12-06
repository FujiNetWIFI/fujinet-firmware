/* stub/pico/multicore.h -- core1's stop and start; the test defines them. */
#ifndef STUB_PICO_MULTICORE_H
#define STUB_PICO_MULTICORE_H

void multicore_reset_core1(void);
void multicore_launch_core1(void (*entry)(void));

#endif /* STUB_PICO_MULTICORE_H */
