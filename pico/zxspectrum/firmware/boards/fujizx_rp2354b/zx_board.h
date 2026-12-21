/* zx_board.h -- the FujiNet ZX Spectrum card's own pieces of the bus model
 * (include/zx_card.h): the pins past the shared map, and the hooks where a board built round
 * the card's circuit adds its own (boards/<board>/zx_board.h, picked by boards/<board>.cmake).
 * The card adds nothing: each hook leaves it to zx_card.h and compiles away. */
#ifndef ZX_BOARD_H
#define ZX_BOARD_H

#define ZX_ROM2OE_PIN     32u    /* holds /ROM2 OE high, +2A/+3 only          */
#define ZX_DBG_TX_PIN     44u
#define ZX_DBG_RX_PIN     45u

/* The board's own decode of 7FFD / 1FFD and its ROM: true when it set the bus's ROM state. */
ZX_INLINE bool zx_board_rom_update(zx_bus_t *bus)
{
    (void)bus;
    return false;
}

/* A write to a port the board decodes itself: true, and *event for core0 or the board. */
ZX_INLINE bool zx_board_io_write(zx_bus_t *bus, uint16_t port, uint8_t data,
                                 enum zx_event *event)
{
    (void)bus;
    (void)port;
    (void)data;
    (void)event;
    return false;
}

/* A read of an odd port the board decodes itself: true, and *answer (with *data) or not. */
ZX_INLINE bool zx_board_io_read(zx_bus_t *bus, uint16_t port, uint8_t *data, bool *answer)
{
    (void)bus;
    (void)port;
    (void)data;
    (void)answer;
    return false;
}

/* The board keeps the card's own ROM, traps and ports off and runs only its own. */
ZX_INLINE bool zx_board_card_off(const zx_bus_t *bus)
{
    (void)bus;
    return false;
}

/* /RESET: the board's own state. */
ZX_INLINE void zx_board_reset(zx_bus_t *bus)
{
    (void)bus;
}

#endif /* ZX_BOARD_H */
