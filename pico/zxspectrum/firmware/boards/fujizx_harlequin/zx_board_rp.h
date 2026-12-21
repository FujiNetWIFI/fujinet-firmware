/* zx_board_rp.h -- Harlequin-FN's RP2354B side (src/main.c): the ROM set served while /ROMCS
 * reads low, the AY's writes stamped for core0's model, and the start-up that loads the set
 * and holds the Z80 until core1 serves it (zx_harlequin.c). */
#ifndef ZX_BOARD_RP_H
#define ZX_BOARD_RP_H

#include "zx_harlequin.h"

/* no /ROM2 OE: one ROM, one /CE */
#define ZX_BOARD_OUTPUTS
#define ZX_BOARD_HI_OUTPUTS 0u

/* /ROMCS reaches GP32 about 70 ns after /MREQ (Don's U22 and R7, a 2G17 and 1k): look this
 * many times, about 160 ns at five clocks a look, before leaving the read to someone else. */
#define ZX_HQ_ROMCS_TRIES 8u

ZX_INLINE void zx_board_window_in(void)
{
}

ZX_INLINE void zx_board_window_out(void)
{
}

/* The ROM set's byte, once /ROMCS says Don's decoder selects the ROM. */
ZX_INLINE const uint8_t *zx_board_rom_read(uint16_t addr)
{
    const uint8_t *ptr = zx_hq_rom_ptr(addr);

    if (ptr)
        for (unsigned tries = 0; tries < ZX_HQ_ROMCS_TRIES; tries++)
            if (!(sio_hw->gpio_hi_in & HIGH_GPIO_BIT(ZX_ROMCS_SENSE_PIN)))
                return ptr;
    return NULL;
}

/* An AY register written: stamped for core0's model, not the service's. */
ZX_INLINE enum zx_event zx_board_note(enum zx_event event)
{
    if (event != ZX_EV_BOARD)
        return event;
    zx_ay_note(timer_hw->timerawl, (uint8_t)zx_bus.note_offset,
               zx_hq.ay_regs[zx_bus.note_offset]);
    return ZX_EV_NONE;
}

ZX_INLINE void zx_board_reset_ended(void)
{
    if (zx_hq.ay_on)
        zx_ay_note(timer_hw->timerawl, ZX_AY_EV_RESET, 0);
}

/* JP_FLASH (RIGHT) and JP_AY (FIRE) bridged: Don's chips are fitted and answer. */
static inline bool zx_board_start(uint16_t inputs, const zx_platform_t *platform)
{
    return zx_hq_start((inputs & (1u << ZX_SR_RIGHT)) != 0, (inputs & (1u << ZX_SR_FIRE)) != 0,
                       (inputs & (1u << ZX_SR_DIP_CARD_OFF)) != 0,
                       (inputs & (1u << ZX_SR_NMI_BUTTON)) != 0, platform);
}

#endif /* ZX_BOARD_RP_H */
