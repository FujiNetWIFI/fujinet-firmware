/* zx_board.h -- Harlequin-FN's pieces of the bus model (include/zx_card.h): Don Superfo's
 * decode of 7FFD / 1FFD and of the AY, the ROM set the RP serves in his flash's place, and the
 * AY's registers. zx_card.h calls the zx_board_* hooks; the card's own
 * (boards/fujizx_rp2354b/) do nothing. */
#ifndef ZX_BOARD_H
#define ZX_BOARD_H

#include "zx_ay.h"

/* One ROM chip, one /CE, so no /ROM2 OE: GP32 reads /ROMCS back instead, low while Don's
 * decoder selects the ROM (special paging and an interface on the edge hold it high). GP44 and
 * GP45, one PWM slice, play the AY in the card's debug-UART place (its pads probe them). */
#define ZX_ROMCS_SENSE_PIN 32u
#define ZX_AY_PWM_R_PIN   44u    /* the slice's channel A                     */
#define ZX_AY_PWM_L_PIN   45u    /* its channel B                             */

#define ZX_HQ_ROM_BANK    0x4000u

typedef struct {
    const uint8_t *sysrom;         /* the ROM set, four 16K banks; NULL: U2 holds it */
    const uint8_t *sysrom_bank;    /* the bank in place: 1FFD bit 2, 7FFD bit 4 */
    bool card_off;                 /* the card-off DIP: the ROM and the AY only */
    bool ay_on;                    /* the RP is the AY: U54's socket is empty   */
    uint8_t ay_select;             /* the register FFFD selected last           */
    uint8_t ay_regs[ZX_AY_REGS];
} zx_hq_t;

extern zx_hq_t zx_hq;              /* core1 reads it: in SRAM (ZX_BOARD_CORE1) */

/* Don's latches page as a +3's whatever ROM set is in: special paging (U58's MODE), the lock,
 * and the ROM bank (R1 = 1FFD bit 2, ROM0 = 7FFD bit 4, the flash's A15 and A14) on every set.
 * Which bank is 48 BASIC is the set's own: the fingerprint's model says. */
ZX_INLINE bool zx_board_rom_update(zx_bus_t *bus)
{
    unsigned bank = ((bus->port1ffd & ZX_1FFD_ROM_HIGH) ? 2u : 0u)
                    | ((bus->port7ffd & ZX_7FFD_ROM) ? 1u : 0u);

    bus->all_ram = (bus->port1ffd & ZX_1FFD_ALL_RAM) != 0;
    bus->locked = (bus->port7ffd & ZX_7FFD_LOCK) != 0;
    if (zx_hq.sysrom)
        zx_hq.sysrom_bank = zx_hq.sysrom + bank * ZX_HQ_ROM_BANK;
    if (bus->model == ZX_MODEL_128K)
        bus->basic48 = !bus->all_ram && (bank & 1u);
    else if (bus->model == ZX_MODEL_PLUS3)
        bus->basic48 = !bus->all_ram && bank == 3u;
    else
        bus->basic48 = !bus->all_ram;
    return true;
}

/* Don's U4 (74HC138), enabled by /IORQ, M1 high and A15, A1 and the lock all low: 7FFD on A14
 * high (A13 either way), 1FFD on A14 and A13 low (A12 not decoded); A13 high, A14 low is the
 * +3's disk port, nothing here. A0 isn't decoded: even ports page too. */
ZX_INLINE void zx_hq_paging_write(zx_bus_t *bus, uint16_t port, uint8_t data)
{
    if (port & 0x4000)
        bus->saw_7ffd = true;
    else if (!(port & 0x2000))
        bus->saw_1ffd = true;
    if (bus->locked)
        return;
    if (port & 0x4000)
        bus->port7ffd = data;
    else if (!(port & 0x2000))
        bus->port1ffd = data;
    zx_board_rom_update(bus);
}

/* Don's U56 (74HC138) and U51: the AY on A15 high, A1 low; A14 high selects a register (FFFD)
 * or reads it, low writes it (BFFD). A0 isn't decoded either. */
#define ZX_AY_PORT_MASK   0x8002u
#define ZX_AY_PORT_MATCH  0x8000u
#define ZX_AY_PORT_SELECT 0x4000u

ZX_INLINE enum zx_event zx_hq_ay_write(zx_bus_t *bus, uint16_t port, uint8_t data)
{
    unsigned reg = zx_hq.ay_select;

    if (port & ZX_AY_PORT_SELECT) {
        zx_hq.ay_select = data & (ZX_AY_REGS - 1u);
        return ZX_EV_NONE;
    }
    if (!zx_hq.ay_on)
        return ZX_EV_NONE;
    zx_hq.ay_regs[reg] = data & zx_ay_mask(reg);
    bus->note_offset = (uint16_t)reg;
    return ZX_EV_BOARD;
}

/* A read of the selected register; the I/O ports read high as inputs (nothing on them). */
ZX_INLINE uint8_t zx_hq_ay_read(void)
{
    unsigned reg = zx_hq.ay_select;
    uint8_t mixer = zx_hq.ay_regs[ZX_AY_MIXER];

    if (reg == ZX_AY_PORT_A)
        return (mixer & 0x40) ? zx_hq.ay_regs[reg] : 0xFF;
    if (reg == ZX_AY_PORT_B)
        return (mixer & 0x80) ? zx_hq.ay_regs[reg] : 0xFF;
    return zx_hq.ay_regs[reg];
}

/* The ULA's border, Don's AY and paging on every port that decodes them; the card's own ports
 * go on to zx_card.h (odd, A1 high), unless the card is off. A register write is ZX_EV_BOARD,
 * the register in note_offset. */
ZX_INLINE bool zx_board_io_write(zx_bus_t *bus, uint16_t port, uint8_t data,
                                 enum zx_event *event)
{
    if (!(port & 1))
        bus->border = data & 0x07;     /* the ULA answers every even port */
    if ((port & ZX_AY_PORT_MASK) == ZX_AY_PORT_MATCH)
        *event = zx_hq_ay_write(bus, port, data);
    else if (!(port & ZX_AY_PORT_MASK))
        zx_hq_paging_write(bus, port, data);
    return !(port & 1) || !(port & 2) || zx_hq.card_off;
}

/* The AY's register on odd ports only (on an even one the ULA would answer too). */
ZX_INLINE bool zx_board_io_read(zx_bus_t *bus, uint16_t port, uint8_t *data, bool *answer)
{
    (void)bus;
    if (zx_hq.ay_on && (port & (ZX_AY_PORT_MASK | ZX_AY_PORT_SELECT))
                       == (ZX_AY_PORT_MATCH | ZX_AY_PORT_SELECT)) {
        *data = zx_hq_ay_read();
        *answer = true;
        return true;
    }
    *answer = false;
    return zx_hq.card_off;
}

ZX_INLINE bool zx_board_card_off(const zx_bus_t *bus)
{
    (void)bus;
    return zx_hq.card_off;
}

/* The AY's /RESET is the Z80's: every register 0. */
ZX_INLINE void zx_board_reset(zx_bus_t *bus)
{
    volatile uint8_t *regs = zx_hq.ay_regs;   /* volatile: GCC would call memset (core1) */

    (void)bus;
    zx_hq.ay_select = 0;
    for (unsigned reg = 0; reg < ZX_AY_REGS; reg++)
        regs[reg] = 0;
}

/* The ROM set's byte for a read of addr below 4000h, or NULL; the RP drives it only while
 * /ROMCS reads low (zx_board_rp.h). */
ZX_INLINE const uint8_t *zx_hq_rom_ptr(uint16_t addr)
{
    return (zx_hq.sysrom && addr < ZX_WINDOW_TOP) ? zx_hq.sysrom_bank + addr : NULL;
}

#endif /* ZX_BOARD_H */
