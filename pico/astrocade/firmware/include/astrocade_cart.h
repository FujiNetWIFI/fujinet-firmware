/* astrocade_cart.h -- pin map and core1 entry for the cartridge bus. */

#ifndef ASTROCADE_CART_H
#define ASTROCADE_CART_H

/* Every fujicade board:
 *   GP0-GP12   A0-A12        one contiguous mask, addr = pins & 0x1FFF
 *   GP13       /ENABLE       pre-decoded cart select, active low
 *   GP14-GP21  D0-D7
 *   GP22       self-test trigger (a test pad on Rev0)
 *   GP25       LED
 *   GP26       VSENSE: console 5V through a divider (Rev0 only)
 *   GP27       debug UART TX (a test pad on Rev0)
 */
#define ADDR_MASK   0x00001FFFu
#define EN_PIN      13
#define EN_MASK     (1u << EN_PIN)
#define D0_PIN      14
#define DATA_MASK   (0xFFu << D0_PIN)
#define VSENSE_PIN  26

#define BUS_GPIO_MASK (ADDR_MASK | EN_MASK | DATA_MASK)

/* core1 serves while (pins & SERVE_MASK) == SERVE_WANT: Enable low and, where the board
 * senses it, the console on. */
#ifdef FUJICADE_VSENSE
#define VSENSE_MASK (1u << VSENSE_PIN)
#else
#define VSENSE_MASK 0u
#endif
#define SERVE_MASK  (EN_MASK | VSENSE_MASK)
#define SERVE_WANT  VSENSE_MASK

void astrocade_core1_main(void);

#endif /* ASTROCADE_CART_H */
