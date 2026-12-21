/* zx_board_rp.h -- the FujiNet ZX Spectrum card's RP2354B side of its board (src/main.c):
 * /ROM2 OE with the window, and the hooks where another board adds its own (a ROM it serves, a
 * chip it plays, its start-up). The card's drive /ROM2 OE or do nothing. */
#ifndef ZX_BOARD_RP_H
#define ZX_BOARD_RP_H

/* outputs past the shared ones, and those in the high bank cleared at power-down */
#define ZX_BOARD_OUTPUTS    ZX_ROM2OE_PIN,
#define ZX_BOARD_HI_OUTPUTS HIGH_GPIO_BIT(ZX_ROM2OE_PIN)

/* core1: the window in (ROMCS and DENY are high) and out */
ZX_INLINE void zx_board_window_in(void)
{
    if (zx_bus.rom2oe_on)
        sio_hw->gpio_hi_set = HIGH_GPIO_BIT(ZX_ROM2OE_PIN);
}

ZX_INLINE void zx_board_window_out(void)
{
    sio_hw->gpio_hi_clr = HIGH_GPIO_BIT(ZX_ROM2OE_PIN);
}

/* core1: the board's byte for a read of addr the card doesn't answer, or NULL */
ZX_INLINE const uint8_t *zx_board_rom_read(uint16_t addr)
{
    (void)addr;
    return NULL;
}

/* core1: a write's event, the board's own taken out */
ZX_INLINE enum zx_event zx_board_note(enum zx_event event)
{
    return event;
}

/* core1: /RESET has ended */
ZX_INLINE void zx_board_reset_ended(void)
{
}

/* core0, before the service: true keeps the card off (the card-off DIP) */
static inline bool zx_board_start(uint16_t inputs, const zx_platform_t *platform)
{
    (void)platform;
    return (inputs & (1u << ZX_SR_DIP_CARD_OFF)) != 0;
}

/* core0: core1 serves the bus; then every pass of the main loop */
static inline void zx_board_running(void)
{
}

static inline void zx_board_service(void)
{
}

#endif /* ZX_BOARD_RP_H */
