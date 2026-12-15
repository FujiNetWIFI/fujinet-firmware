/* zx_w5100.h -- SpectraNet's W5100, core0's half. Its 32K (registers from 0000h, the
 * sockets' transmit buffers at 4000h, receive buffers at 6000h) is RAM that core1 serves
 * at pages 40h-47h. core1 stores the Z80's writes and does what the chip does at once
 * (zx_sn_reg_write() in zx_card.h); core0 does the networking. Socket n is FujiNet network
 * device n+1.
 */

#ifndef ZX_W5100_H
#define ZX_W5100_H

#include <stdint.h>

#include "fujibus.h"

#define ZX_W5100_SIZE    0x8000u
#define ZX_W5100_SOCKETS 4u

/* The chip's own registers the card sets; the sockets' are enum zx_w5100_reg (zx_card.h). */
enum zx_w5100_common {
    ZX_W5100_MR = 0x00,
    ZX_W5100_RTR = 0x17,           /* retry time, 2 bytes                       */
    ZX_W5100_RCR = 0x19,           /* retry count                               */
    ZX_W5100_RMSR = 0x1A,          /* receive buffer sizes                      */
    ZX_W5100_TMSR = 0x1B,          /* transmit buffer sizes                     */
};

/* A FujiBus transaction, as fujibus_transact() makes one. */
typedef fb_status_t (*zx_transact_fn)(uint8_t device, uint8_t command,
                                      const fb_param_t *params, unsigned nparams,
                                      const uint8_t *payload, uint16_t payload_len,
                                      uint32_t timeout_ms, fb_reply_t *reply);

extern uint8_t zx_w5100[ZX_W5100_SIZE];

/* transact reaches the FujiNet; now_ms paces the polling. */
void zx_w5100_init(zx_transact_fn transact, uint32_t (*now_ms)(void));

/* The chip's reset: MR's bit 7, SpectraNet's control port, or the Spectrum's. */
void zx_w5100_reset(void);

/* A ZX_EV_W5100: the Z80 wrote data at register addr, and core1 has done its part. */
void zx_w5100_write(uint16_t addr, uint8_t data);

/* A ZX_EV_SN_SEND, with its event's offset. */
void zx_w5100_send(uint16_t note);

/* What has come in on each open socket, a little at a time. */
void zx_w5100_service(void);

#endif /* ZX_W5100_H */
