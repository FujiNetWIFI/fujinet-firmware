/* zx_card.h -- the ZX Spectrum edge as the RP2354B sees it: the GPIO map, the window and
 * its pages, the M1 traps, port decode and the snoops. core1, the MAME device and the host
 * tests share it, so everything a bus cycle runs is inline and touches no hardware. The card
 * answers only for 0x0000-0x3FFF, by holding the internal ROM off, and for its own ports. */
#ifndef ZX_CARD_H
#define ZX_CARD_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "zx_inline.h"
#include "fuji_mailbox.h"
#if FUJIZX_HARLEQUIN
#include "zx_ay.h"
#endif

/* --------------------------------------------------------------------------
 * GPIO map (RP2354B). The cycle's inputs fill GPIO0-28, so one read of gpio_in has
 * all of it; ROMCS and DENY follow in the same bank, ROM2OE is in the high bank.
 * -------------------------------------------------------------------------- */
#define ZX_A0_PIN         0u     /* A0-A15, one-way '245s                     */
#define ZX_D0_PIN         16u    /* D0-D7, '245 with 33R series               */
#define ZX_MREQ_PIN       24u
#define ZX_IORQ_PIN       25u
#define ZX_RD_PIN         26u
#define ZX_WR_PIN         27u
#define ZX_M1_PIN         28u
#define ZX_DRIVE_PIN      29u    /* data '245 DIR; its OE is DRIVE.RD* in hardware */
#define ZX_ROMCS_PIN      30u    /* holds /ROMCS and /ROM1 OE high            */
#define ZX_DENY_PIN       31u    /* holds the through-port's A15 high         */
#if FUJIZX_HARLEQUIN
/* Harlequin-FN (boards/fujizx_harlequin.h): one ROM chip, one /CE, so no /ROM2 OE. GP32 reads
 * /ROMCS back instead, low while Don Superfo's decoder selects the ROM (special paging and an
 * interface on the edge hold it high); GP44 and GP45, one PWM slice, play the AY in the debug
 * UART's place (its test pads probe them). */
#define ZX_ROMCS_SENSE_PIN 32u
#define ZX_AY_PWM_R_PIN   44u    /* the slice's channel A                     */
#define ZX_AY_PWM_L_PIN   45u    /* its channel B                             */
#else
#define ZX_ROM2OE_PIN     32u    /* holds /ROM2 OE high, +2A/+3 only          */
#endif
#define ZX_CLK_PIN        33u    /* the Z80 clock; not on every edge          */
#define ZX_INT_PIN        34u
#define ZX_RESET_PIN      35u    /* reads /RESET                              */
#define ZX_RESET_PULL_PIN 36u    /* 2G07: high pulls /RESET low               */
#define ZX_NMI_PULL_PIN   37u    /* 2G07: high pulls /NMI low                 */
#define ZX_EAR_PIN        38u    /* to the EAR socket: held low, a silent tape */
#define ZX_SR_LOAD_PIN    39u    /* 74LVC165: joystick, NMI button, DIPs      */
#define ZX_SR_CLK_PIN     40u
#define ZX_SR_DATA_PIN    41u
#define ZX_PWROK_PIN      42u    /* high while the edge's +5V is up           */
#if !FUJIZX_HARLEQUIN
#define ZX_DBG_TX_PIN     44u
#define ZX_DBG_RX_PIN     45u
#endif
#define ZX_LED_PIN        47u    /* lit while the ESP32's link is up          */

#define ZX_ADDR_MASK      0xFFFFu
#define ZX_DATA_MASK      (0xFFu << ZX_D0_PIN)
#define ZX_MREQ_MASK      (1u << ZX_MREQ_PIN)
#define ZX_IORQ_MASK      (1u << ZX_IORQ_PIN)
#define ZX_RD_MASK        (1u << ZX_RD_PIN)
#define ZX_WR_MASK        (1u << ZX_WR_PIN)
#define ZX_M1_MASK        (1u << ZX_M1_PIN)
#define ZX_DRIVE_MASK     (1u << ZX_DRIVE_PIN)
#define ZX_ROMCS_MASK     (1u << ZX_ROMCS_PIN)
#define ZX_DENY_MASK      (1u << ZX_DENY_PIN)

/* --------------------------------------------------------------------------
 * The window: four 4K slots, each showing one 4K page.
 * -------------------------------------------------------------------------- */
#define ZX_SLOTS          4u
#define ZX_SLOT_SHIFT     12u
#define ZX_SLOT_SIZE      0x1000u
#define ZX_WINDOW_TOP     0x4000u
#define ZX_PAGES          256u

/* Page numbers, as SpectraNet numbers them where the two overlap. */
enum zx_page {
    ZX_PAGE_ROM = 0x00,        /* 0x00-0x1F: the FujiNet ROM, or SpectraNet's flash */
    ZX_PAGE_CONFIG = 0x20,     /* 0x20-0x2F: CONFIG, which the ROM copies to RAM */
    ZX_PAGE_W5100 = 0x40,      /* 0x40-0x47: SpectraNet's W5100                 */
    ZX_PAGE_MAILBOX = 0x48,
    ZX_PAGE_STAGE = 0x50,      /* 0x50-0x53: the cartridge the card was sent    */
    ZX_PAGE_RAM = 0xC0,        /* 0xC0-0xDF: card RAM                           */
};

#define ZX_ROM_PAGES      0x20u
#define ZX_CONFIG_PAGES   0x10u
#define ZX_STAGE_PAGES    0x04u
#define ZX_RAM_PAGES      0x20u

/* --------------------------------------------------------------------------
 * Ports, decoded on all 16 bits. The native set sits in the unassigned ZXI block at
 * 0x283B; SpectraNet mode answers SpectraNet's own instead.
 * -------------------------------------------------------------------------- */
enum zx_port {
    ZX_PORT_PAGE_A = 0x283B,       /* write: the page in slot 1                 */
    ZX_PORT_PAGE_B = 0x293B,       /* write: the page in slot 2                 */
    ZX_PORT_CONTROL = 0x2A3B,      /* write ZX_CTL_*; read ZX_STS_*             */
    ZX_PORT_PRINTER = 0x2C3B,      /* write: one byte for the FujiNet printer   */
    ZX_PORT_SN_PAGE_A = 0x003B,
    ZX_PORT_SN_PAGE_B = 0x013B,
    ZX_PORT_SN_TRAP = 0x023B,      /* write: trap address, low then high; read: CPLD version */
    ZX_PORT_SN_CONTROL = 0x033B,
    ZX_PORT_7FFD = 0x7FFD,         /* 128K paging                               */
    ZX_PORT_1FFD = 0x1FFD,         /* +2A/+3 paging                             */
};

#define ZX_ZXPRINTER_LOW  0xFBu    /* the ZX Printer, decoded on the low byte alone */
#define ZX_ZXPRINTER_READ 0x81u    /* D7 start of line, D0 encoder: the ROM never waits */
#define ZX_KEMPSTON_MASK  0xE1u    /* A0 high, A5-A7 low: 0x1F and its mirrors  */
#define ZX_KEMPSTON_MATCH 0x01u

/* The ZX Printer's output bits. */
enum zx_zxprinter_bit {
    ZX_ZXPRN_STOP = 0x04,          /* motor off                                 */
    ZX_ZXPRN_STYLUS = 0x80,        /* a dot                                     */
};

/* The paging bits the card follows. */
enum zx_7ffd_bit {
    ZX_7FFD_SCREEN = 0x08,         /* the shadow screen                         */
    ZX_7FFD_ROM = 0x10,            /* 128K: ROM 1; +2A/+3: ROM 3 with 1FFD's    */
    ZX_7FFD_LOCK = 0x20,
};

enum zx_1ffd_bit {
    ZX_1FFD_ALL_RAM = 0x01,        /* special paging: no ROM in the window      */
    ZX_1FFD_ROM_HIGH = 0x04,
};

/* RETN, ED 45: our NMI handler is done. */
enum zx_opcode {
    ZX_OP_PREFIX_ED = 0xED,
    ZX_OP_RETN = 0x45,
};

/* ZX_PORT_CONTROL. */
enum zx_control {
    ZX_CTL_PAGED = 0x01,           /* write 1 to page the window in, 0 to page it out */
    ZX_CTL_NMI_DONE = 0x04,        /* our NMI is over: what RETN would tell us  */
};

enum zx_status {
    ZX_STS_PAGED = 0x01,
    ZX_STS_ID = 0xA0,              /* always set: a FujiNet card answers here   */
};

/* SpectraNet's control register, written; the low three bits read back the border. */
enum zx_sn_control {
    ZX_SN_CTL_PAGEIN = 0x01,
    ZX_SN_CTL_TRAP = 0x08,
    ZX_SN_CTL_W5100_RUN = 0x80,    /* low holds the W5100 in reset             */
};

enum zx_sn_status {
    ZX_SN_STS_TRAP = 0x08,
    ZX_SN_STS_7FFD_SCREEN = 0x10,
    ZX_SN_STS_LINK_DOWN = 0x40,
    ZX_SN_STS_ALWAYS = 0x80,
};

#define ZX_SN_CPLD_VERSION 0x03u

/* SpectraNet's W5100: its registers fill page 0x40, its sockets' at 0x0400 + n * 0x100. */
#define ZX_W5100_SOCK_BASE 0x0400u
#define ZX_W5100_SOCK_END  0x0800u
#define ZX_W5100_BUF_SIZE  0x0800u     /* 2K a socket each way, as SpectraNet sets them */

enum zx_w5100_reg {
    ZX_SN_MR = 0x00, ZX_SN_CR = 0x01, ZX_SN_IR = 0x02, ZX_SN_SR = 0x03, ZX_SN_PORT = 0x04,
    ZX_SN_DIPR = 0x0C, ZX_SN_DPORT = 0x10, ZX_SN_TX_FSR = 0x20, ZX_SN_TX_RD = 0x22,
    ZX_SN_TX_WR = 0x24, ZX_SN_RX_RSR = 0x26, ZX_SN_RX_RD = 0x28,
    ZX_SN_RX_WR = 0x2A,            /* not the chip's: where core0 has filled to */
    ZX_SN_OPENS = 0x2C,            /* not the chip's: counts OPENs, for core0   */
};

enum zx_w5100_cmd {
    ZX_SN_CMD_OPEN = 0x01, ZX_SN_CMD_LISTEN = 0x02, ZX_SN_CMD_CONNECT = 0x04,
    ZX_SN_CMD_DISCON = 0x08, ZX_SN_CMD_CLOSE = 0x10, ZX_SN_CMD_SEND = 0x20,
    ZX_SN_CMD_SEND_MAC = 0x21, ZX_SN_CMD_RECV = 0x40,
};

enum zx_w5100_state {
    ZX_SN_SR_CLOSED = 0x00, ZX_SN_SR_INIT = 0x13, ZX_SN_SR_LISTEN = 0x14,
    ZX_SN_SR_SYNSENT = 0x15, ZX_SN_SR_ESTABLISHED = 0x17, ZX_SN_SR_CLOSE_WAIT = 0x1C,
    ZX_SN_SR_UDP = 0x22,
};

enum zx_w5100_irq {
    ZX_SN_IR_CON = 0x01, ZX_SN_IR_DISCON = 0x02, ZX_SN_IR_RECV = 0x04,
    ZX_SN_IR_TIMEOUT = 0x08, ZX_SN_IR_SEND_OK = 0x10,
};

enum zx_w5100_proto { ZX_SN_PROTO_TCP = 1, ZX_SN_PROTO_UDP = 2 };

/* A SEND's event: the socket, and TX_WR as it was, which is enough below 16K. */
#define ZX_SN_SEND_NOTE(sock, tx_wr) ((uint16_t)(((sock) << 14) | ((tx_wr) & 0x3FFFu)))
#define ZX_SN_SEND_SOCK(note)        ((unsigned)((note) >> 14))
#define ZX_SN_SEND_MASK              0x3FFFu

/* --------------------------------------------------------------------------
 * M1 traps. The map marks every address a fetch may trap at; zx_trap_kind() decides.
 * -------------------------------------------------------------------------- */
#define ZX_TRAP_MAP_SIZE  (0x10000u / 8u)

enum zx_trap_addr {
    ZX_TRAP_RST8 = 0x0008,         /* the ROM's error restart: % statements     */
    ZX_TRAP_NMI = 0x0066,
    ZX_TRAP_EXIT = 0x007C,         /* the window leaves after this fetch (RET)  */
    ZX_TRAP_ENTRY = 0x3FF8,        /* 0x3FF8-0x3FFF: a CALL into the card      */
};

enum zx_trap_kind {
    ZX_TRAP_NONE = 0,
    ZX_TRAP_ENTER,                 /* page in before this fetch                 */
    ZX_TRAP_LEAVE,                 /* page out after this fetch                 */
    ZX_TRAP_RAISE_NMI,             /* SpectraNet's programmable trap            */
};

/* What a cycle leaves for core0, through the ring. */
enum zx_event {
    ZX_EV_NONE = 0,
    ZX_EV_MAILBOX,                 /* a write to the mailbox page: offset, data */
    ZX_EV_PRINTER,                 /* a byte for the FujiNet printer            */
    ZX_EV_ZXROW,                   /* the ZX Printer finished a row             */
    ZX_EV_ZXSTOP,                  /* the ZX Printer's motor stopped            */
    ZX_EV_SN_CONTROL,              /* SpectraNet control written: data          */
    ZX_EV_FLASH,                   /* a write to a SpectraNet flash page        */
    ZX_EV_W5100,                   /* a W5100 register core0 acts on: offset, data */
    ZX_EV_SN_SEND,                 /* SEND: offset is ZX_SN_SEND_NOTE()         */
#if FUJIZX_HARLEQUIN
    ZX_EV_AY,                      /* an AY register written: offset is the register */
#endif
};

#define ZX_BOOT_BYTES     4u       /* every ROM reads 0x0000-0x0003 first: the fingerprint */
#define ZX_PRN_ROW_BYTES  32u      /* 256 dots                                  */
#define ZX_PRN_ROWS       32u      /* a power of two: the ring wraps by a mask  */

typedef struct {
    /* Each slot's memory, or NULL where a read isn't answered or a write is dropped. */
    const uint8_t *slot_rd[ZX_SLOTS];
    uint8_t *slot_wr[ZX_SLOTS];
    uint8_t slot_page[ZX_SLOTS];
    /* Page number to memory for the mode, filled in by core0. */
    const uint8_t *const *page_rd;
    uint8_t *const *page_wr;
    const uint8_t *trap_map;

    uint8_t mode;                  /* ZX_MODE_*                                 */
    uint8_t model;                 /* ZX_MODEL_*                                */
    bool paged;                    /* the window is in, the internal ROM held off */
    bool reset_paged;              /* where a reset starts                      */
    bool io_paged;                 /* paged by a port write, which may page out */
    bool leave_after;              /* page out once this fetch ends            */
    bool nmi_pending;              /* our NMI is up: take the next 0x0066       */

    bool rst8_on;                  /* the % statements' trap, set by core0      */
    uint8_t *sn_regs;              /* SpectraNet's W5100 registers, page 0x40   */
    uint16_t note_offset;          /* the offset a memory write's event carries */

    bool sn_trap_on;               /* SpectraNet's programmable trap            */
    bool sn_trap_high;             /* the next 0x023B write is the high byte    */
    uint16_t sn_trap_addr;

    uint8_t port7ffd, port1ffd, border;
    bool basic48;                  /* the internal ROM in place is 48 BASIC     */
    bool all_ram;                  /* +2A/+3 special paging: stay off the bus   */
    bool locked;                   /* 7FFD bit 5                                */
    bool saw_7ffd, saw_1ffd;       /* model evidence from the first boot        */

    bool rom2oe_on;                /* drive /ROM2 OE too: a +2A/+3, or the DIP says so */
    bool kempston_on;
    uint8_t joystick;              /* Kempston bits: 000FUDLR                   */
    bool link_up;

    bool zxprinter_on;
    bool prn_after_in;             /* the next OUT 0xFB is a dot               */
    uint16_t prn_dot;
    uint8_t prn_rows[ZX_PRN_ROWS][ZX_PRN_ROW_BYTES];
    volatile uint8_t prn_head;     /* core1 writes                              */
    volatile uint8_t prn_tail;     /* core0 writes                              */

    uint8_t last_opcode;           /* the byte the previous M1 read, for RETN   */
    uint8_t boot_bytes[ZX_BOOT_BYTES];  /* the internal ROM's first bytes after reset */
    volatile uint8_t boot_count;
#if FUJIZX_HARLEQUIN
    const uint8_t *sysrom;         /* the ROM set, four 16K banks; NULL: U2 holds it */
    const uint8_t *sysrom_bank;    /* the bank in place: 1FFD bit 2, 7FFD bit 4 */
    bool card_off;                 /* the card-off DIP: the ROM and the AY only */
    bool ay_on;                    /* the RP is the AY: U54's socket is empty   */
    uint8_t ay_select;             /* the register FFFD selected last           */
    uint8_t ay_regs[ZX_AY_REGS];
#endif
} zx_bus_t;

/* --------------------------------------------------------------------------
 * Paging, the snoops and which internal ROM is in place.
 * -------------------------------------------------------------------------- */
#if FUJIZX_HARLEQUIN
#define ZX_ROM_BANK       0x4000u

/* Don Superfo's latches page as a +3's whatever ROM set is in: special paging (U58's MODE), the
 * lock, and the ROM bank (R1 = 1FFD bit 2, ROM0 = 7FFD bit 4, the flash's A15 and A14) on
 * every set. Which bank is 48 BASIC is the set's own: the fingerprint's model says. */
ZX_INLINE void zx_rom_update(zx_bus_t *bus)
{
    unsigned bank = ((bus->port1ffd & ZX_1FFD_ROM_HIGH) ? 2u : 0u) | ((bus->port7ffd & ZX_7FFD_ROM) ? 1u : 0u);

    bus->all_ram = (bus->port1ffd & ZX_1FFD_ALL_RAM) != 0;
    bus->locked = (bus->port7ffd & ZX_7FFD_LOCK) != 0;
    if (bus->sysrom)
        bus->sysrom_bank = bus->sysrom + bank * ZX_ROM_BANK;
    if (bus->model == ZX_MODEL_128K)
        bus->basic48 = !bus->all_ram && (bank & 1u);
    else if (bus->model == ZX_MODEL_PLUS3)
        bus->basic48 = !bus->all_ram && bank == 3u;
    else
        bus->basic48 = !bus->all_ram;
}
#else
ZX_INLINE void zx_rom_update(zx_bus_t *bus)
{
    bus->all_ram = false;
    bus->locked = false;
    if (bus->model == ZX_MODEL_128K) {
        bus->basic48 = (bus->port7ffd & ZX_7FFD_ROM) != 0;
        bus->locked = (bus->port7ffd & ZX_7FFD_LOCK) != 0;
    } else if (bus->model == ZX_MODEL_PLUS3) {
        bus->all_ram = (bus->port1ffd & ZX_1FFD_ALL_RAM) != 0;
        bus->basic48 = !bus->all_ram && (bus->port7ffd & ZX_7FFD_ROM)
                       && (bus->port1ffd & ZX_1FFD_ROM_HIGH);
        bus->locked = (bus->port7ffd & ZX_7FFD_LOCK) != 0;
    } else {
        bus->basic48 = true;
    }
}
#endif

ZX_INLINE void zx_select(zx_bus_t *bus, unsigned slot, uint8_t page)
{
    bus->slot_page[slot] = page;
    bus->slot_rd[slot] = bus->page_rd[page];
    bus->slot_wr[slot] = bus->page_wr[page];
}

#if FUJIZX_HARLEQUIN
/* Don's U4 (74HC138), enabled by /IORQ, M1 high and A15, A1 and the lock all low: 7FFD on A14
 * high (A13 either way), 1FFD on A14 and A13 low (A12 not decoded); A13 high, A14 low is the
 * +3's disk port, nothing here. A0 isn't decoded: zx_io_write calls this for even ports too. */
ZX_INLINE void zx_paging_write(zx_bus_t *bus, uint16_t port, uint8_t data)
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
    zx_rom_update(bus);
}

/* Don's U56 (74HC138) and U51: the AY on A15 high, A1 low; A14 high selects a register
 * (FFFD) or reads it, low writes it (BFFD). A0 isn't decoded either. */
#define ZX_AY_PORT_MASK   0x8002u
#define ZX_AY_PORT_MATCH  0x8000u
#define ZX_AY_PORT_SELECT 0x4000u

ZX_INLINE enum zx_event zx_ay_port_write(zx_bus_t *bus, uint16_t port, uint8_t data)
{
    unsigned reg = bus->ay_select;

    if (port & ZX_AY_PORT_SELECT) {
        bus->ay_select = data & (ZX_AY_REGS - 1u);
        return ZX_EV_NONE;
    }
    if (!bus->ay_on)
        return ZX_EV_NONE;
    bus->ay_regs[reg] = data & zx_ay_mask(reg);
    bus->note_offset = (uint16_t)reg;
    return ZX_EV_AY;
}

/* A read of the selected register; the I/O ports read high as inputs (nothing on them). */
ZX_INLINE uint8_t zx_ay_read(const zx_bus_t *bus)
{
    unsigned reg = bus->ay_select;
    uint8_t mixer = bus->ay_regs[ZX_AY_MIXER];

    if (reg == ZX_AY_PORT_A)
        return (mixer & 0x40) ? bus->ay_regs[reg] : 0xFF;
    if (reg == ZX_AY_PORT_B)
        return (mixer & 0x80) ? bus->ay_regs[reg] : 0xFF;
    return bus->ay_regs[reg];
}

/* The ROM set's byte for a read of addr below 4000h, or NULL. main.c drives it only while
 * /ROMCS reads low. */
ZX_INLINE const uint8_t *zx_sysrom_ptr(const zx_bus_t *bus, uint16_t addr)
{
    return (bus->sysrom && addr < ZX_WINDOW_TOP) ? bus->sysrom_bank + addr : NULL;
}
#else
/* 7FFD and 1FFD, decoded as each model decodes them; A1 is already low. */
ZX_INLINE void zx_paging_write(zx_bus_t *bus, uint16_t port, uint8_t data)
{
    if (port & 0x8000)
        return;                        /* the AY's ports */
    if (port == ZX_PORT_7FFD)
        bus->saw_7ffd = true;
    else if (port == ZX_PORT_1FFD)
        bus->saw_1ffd = true;
    if (bus->locked)
        return;
    if (bus->model == ZX_MODEL_128K) {
        bus->port7ffd = data;
    } else if (bus->model == ZX_MODEL_PLUS3) {
        if (port & 0x4000)
            bus->port7ffd = data;
        else if ((port & 0x3000) == 0x1000)
            bus->port1ffd = data;
    }
    zx_rom_update(bus);
}
#endif

/* The byte the card answers for a read of addr, or NULL. */
ZX_INLINE const uint8_t *zx_serve_ptr(const zx_bus_t *bus, uint16_t addr)
{
    const uint8_t *base;

    if (!bus->paged || bus->all_ram || addr >= ZX_WINDOW_TOP)
        return NULL;
    base = bus->slot_rd[addr >> ZX_SLOT_SHIFT];
    return base ? base + (addr & (ZX_SLOT_SIZE - 1)) : NULL;
}

ZX_INLINE enum zx_trap_kind zx_trap_kind(const zx_bus_t *bus, uint16_t addr)
{
    bool spectranet = bus->mode == ZX_MODE_SPECTRANET;

#if FUJIZX_HARLEQUIN
    if (bus->card_off)
        return ZX_TRAP_NONE;
#endif
    if (bus->all_ram || bus->mode == ZX_MODE_CARTRIDGE)
        return ZX_TRAP_NONE;
    if (spectranet && bus->sn_trap_on && addr == bus->sn_trap_addr && !bus->paged)
        return ZX_TRAP_RAISE_NMI;
    if (!(bus->trap_map[addr >> 3] & (1u << (addr & 7))))
        return ZX_TRAP_NONE;
    if (addr == ZX_TRAP_EXIT)
        return bus->paged ? ZX_TRAP_LEAVE : ZX_TRAP_NONE;
    if (bus->paged)
        return ZX_TRAP_NONE;
    if (addr >= ZX_TRAP_ENTRY)
        return ZX_TRAP_ENTER;
    switch (addr) {
    case ZX_TRAP_RST8:
        return bus->rst8_on && (spectranet || bus->basic48) ? ZX_TRAP_ENTER : ZX_TRAP_NONE;
    case ZX_TRAP_NMI:
        return bus->nmi_pending ? ZX_TRAP_ENTER : ZX_TRAP_NONE;
    default:
        return ZX_TRAP_NONE;
    }
}

/* What a fetch of addr would read once its trap is taken. Nothing changes yet: an interrupt
 * acknowledge also starts with /M1 and PC on the bus, and only /IORQ, not /MREQ, follows. */
ZX_INLINE const uint8_t *zx_m1_peek(const zx_bus_t *bus, uint16_t addr, enum zx_trap_kind kind)
{
    const uint8_t *base;

    if (kind != ZX_TRAP_ENTER)
        return zx_serve_ptr(bus, addr);
    base = bus->slot_rd[addr >> ZX_SLOT_SHIFT];        /* every ENTER is in the window */
    return base ? base + (addr & (ZX_SLOT_SIZE - 1)) : NULL;
}

/* The fetch is real: take its trap. True if the window moved. */
ZX_INLINE bool zx_m1_take(zx_bus_t *bus, enum zx_trap_kind kind)
{
    switch (kind) {
    case ZX_TRAP_ENTER:
        bus->paged = true;
        bus->io_paged = false;
        return true;
    case ZX_TRAP_LEAVE:
        bus->leave_after = true;
        return false;
    case ZX_TRAP_RAISE_NMI:
        bus->nmi_pending = true;
        return true;
    default:
        return false;
    }
}

/* An M1 fetch of addr is starting. True if the window moved. */
ZX_INLINE bool zx_m1(zx_bus_t *bus, uint16_t addr)
{
    return zx_m1_take(bus, zx_trap_kind(bus, addr));
}

/* A memory read ended with data on the bus, whoever drove it. RETN ends our NMI, and the
 * first reads after a reset fingerprint the internal ROM. True if the window moved. */
ZX_INLINE bool zx_read_done(zx_bus_t *bus, uint16_t addr, uint8_t data, bool fetch)
{
    bool moved = false;

    if (!bus->paged && bus->boot_count < ZX_BOOT_BYTES && addr == bus->boot_count)
        bus->boot_bytes[bus->boot_count++] = data;
    if (!fetch)
        return false;
    if (bus->last_opcode == ZX_OP_PREFIX_ED && data == ZX_OP_RETN && bus->nmi_pending) {
        bus->nmi_pending = false;
        moved = true;
    }
    bus->last_opcode = data;
    if (bus->leave_after) {
        bus->leave_after = false;
        bus->paged = false;
        moved = true;
    }
    return moved;
}

/* --------------------------------------------------------------------------
 * SpectraNet's W5100 registers. The Z80 reads a command's result a few microseconds after
 * writing it, before core0 hears of it, so what the chip does at once is done here: the
 * status a command leaves, Sn_IR's write-1-to-clear, TX_FSR as TX_WR moves, RX_RSR on RECV.
 * The network side is core0's.
 * -------------------------------------------------------------------------- */
ZX_INLINE uint16_t zx_sn_get16(const uint8_t *reg)
{
    return (uint16_t)((reg[0] << 8) | reg[1]);
}

ZX_INLINE void zx_sn_put16(uint8_t *reg, uint16_t value)
{
    reg[0] = (uint8_t)(value >> 8);
    reg[1] = (uint8_t)value;
}

ZX_INLINE void zx_sn_command(uint8_t *sock, uint8_t cmd)
{
    uint8_t proto = sock[ZX_SN_MR] & 0x0F;
    uint16_t waiting;

    switch (cmd) {
    case ZX_SN_CMD_OPEN:
        sock[ZX_SN_SR] = proto == ZX_SN_PROTO_TCP ? ZX_SN_SR_INIT
                         : proto == ZX_SN_PROTO_UDP ? ZX_SN_SR_UDP : ZX_SN_SR_CLOSED;
        zx_sn_put16(&sock[ZX_SN_TX_RD], 0);
        zx_sn_put16(&sock[ZX_SN_TX_WR], 0);
        zx_sn_put16(&sock[ZX_SN_RX_RD], 0);
        zx_sn_put16(&sock[ZX_SN_RX_WR], 0);
        zx_sn_put16(&sock[ZX_SN_RX_RSR], 0);
        zx_sn_put16(&sock[ZX_SN_TX_FSR], ZX_W5100_BUF_SIZE);
        sock[ZX_SN_OPENS]++;
        break;
    case ZX_SN_CMD_LISTEN:
        if (sock[ZX_SN_SR] == ZX_SN_SR_INIT)
            sock[ZX_SN_SR] = ZX_SN_SR_LISTEN;
        break;
    case ZX_SN_CMD_CONNECT:
        if (sock[ZX_SN_SR] == ZX_SN_SR_INIT)
            sock[ZX_SN_SR] = ZX_SN_SR_SYNSENT;
        break;
    case ZX_SN_CMD_DISCON:
    case ZX_SN_CMD_CLOSE:
        sock[ZX_SN_SR] = ZX_SN_SR_CLOSED;
        break;
    case ZX_SN_CMD_RECV:
        waiting = (uint16_t)(zx_sn_get16(&sock[ZX_SN_RX_WR])
                             - zx_sn_get16(&sock[ZX_SN_RX_RD]));
        zx_sn_put16(&sock[ZX_SN_RX_RSR], waiting);
        if (waiting)                   /* the chip says RECV again while data is left */
            __atomic_fetch_or(&sock[ZX_SN_IR], ZX_SN_IR_RECV, __ATOMIC_RELAXED);
        break;
    default:
        break;
    }
    sock[ZX_SN_CR] = 0;
}

ZX_INLINE enum zx_event zx_sn_reg_write(zx_bus_t *bus, uint16_t offset, uint8_t data)
{
    uint8_t *sock;
    unsigned reg;

    if (offset < ZX_W5100_SOCK_BASE || offset >= ZX_W5100_SOCK_END) {
        bus->sn_regs[offset] = data;
        return offset == 0 ? ZX_EV_W5100 : ZX_EV_NONE;     /* MR: its reset bit */
    }
    sock = bus->sn_regs + (offset & ~0xFFu);
    reg = offset & 0xFFu;
    switch (reg) {
    case ZX_SN_CR:
        zx_sn_command(sock, data);
        if (data != ZX_SN_CMD_SEND && data != ZX_SN_CMD_SEND_MAC)
            return ZX_EV_W5100;
        bus->note_offset = ZX_SN_SEND_NOTE((offset - ZX_W5100_SOCK_BASE) >> 8,
                                           zx_sn_get16(&sock[ZX_SN_TX_WR]));
        return ZX_EV_SN_SEND;
    case ZX_SN_IR:
        __atomic_fetch_and(&sock[ZX_SN_IR], (uint8_t)~data, __ATOMIC_RELAXED);
        return ZX_EV_NONE;
    case ZX_SN_SR:
    case ZX_SN_TX_FSR:
    case ZX_SN_TX_FSR + 1:
    case ZX_SN_TX_RD:
    case ZX_SN_TX_RD + 1:
    case ZX_SN_RX_RSR:
    case ZX_SN_RX_RSR + 1:
    case ZX_SN_RX_WR:
    case ZX_SN_RX_WR + 1:
    case ZX_SN_OPENS:
        return ZX_EV_NONE;             /* the chip's own */
    case ZX_SN_TX_WR + 1:
        sock[reg] = data;
        zx_sn_put16(&sock[ZX_SN_TX_FSR],
                    (uint16_t)(ZX_W5100_BUF_SIZE - (uint16_t)(zx_sn_get16(&sock[ZX_SN_TX_WR])
                                                     - zx_sn_get16(&sock[ZX_SN_TX_RD]))));
        return ZX_EV_NONE;
    case ZX_SN_PORT + 1:               /* UDP binds when its port is set */
        sock[reg] = data;
        return ZX_EV_W5100;
    default:
        sock[reg] = data;
        return ZX_EV_NONE;
    }
}

ZX_INLINE enum zx_event zx_mem_write(zx_bus_t *bus, uint16_t addr, uint8_t data)
{
    unsigned slot, offset;
    uint8_t page;
    uint8_t *base;

    if (!bus->paged || bus->all_ram || addr >= ZX_WINDOW_TOP)
        return ZX_EV_NONE;
    slot = addr >> ZX_SLOT_SHIFT;
    offset = addr & (ZX_SLOT_SIZE - 1);
    page = bus->slot_page[slot];
    bus->note_offset = (uint16_t)offset;
    if (page == ZX_PAGE_MAILBOX)
        return offset >= FN_H_REGSEL ? ZX_EV_MAILBOX : ZX_EV_NONE;
    base = bus->slot_wr[slot];
    if (base)
        base[offset] = data;
    if (bus->mode == ZX_MODE_SPECTRANET) {
        if (page < ZX_ROM_PAGES)
            return ZX_EV_FLASH;
        if (page == ZX_PAGE_W5100)
            return zx_sn_reg_write(bus, (uint16_t)offset, data);
    }
    return ZX_EV_NONE;
}

/* --------------------------------------------------------------------------
 * I/O. A read returns true with *data if the card drives the bus.
 * -------------------------------------------------------------------------- */
ZX_INLINE uint8_t zx_sn_status(const zx_bus_t *bus)
{
    return (uint8_t)(bus->border | (bus->sn_trap_on ? ZX_SN_STS_TRAP : 0)
                     | ((bus->port7ffd & ZX_7FFD_SCREEN) ? ZX_SN_STS_7FFD_SCREEN : 0)
                     | (bus->link_up ? 0 : ZX_SN_STS_LINK_DOWN) | ZX_SN_STS_ALWAYS);
}

ZX_INLINE bool zx_io_read(zx_bus_t *bus, uint16_t port, uint8_t *data)
{
    uint8_t low = (uint8_t)port;

    if (!(port & 1))
        return false;                  /* the ULA's */
#if FUJIZX_HARLEQUIN
    /* the AY's register, on odd ports only: on an even one the ULA would answer too */
    if (bus->ay_on && (port & (ZX_AY_PORT_MASK | ZX_AY_PORT_SELECT)) == (ZX_AY_PORT_MATCH | ZX_AY_PORT_SELECT)) {
        *data = zx_ay_read(bus);
        return true;
    }
    if (bus->card_off)
        return false;
#endif
    if (bus->mode == ZX_MODE_SPECTRANET) {
        if (port == ZX_PORT_SN_TRAP) {
            *data = ZX_SN_CPLD_VERSION;
            return true;
        }
        if (port == ZX_PORT_SN_CONTROL) {
            *data = zx_sn_status(bus);
            return true;
        }
    } else if (port == ZX_PORT_CONTROL) {
        *data = (uint8_t)(ZX_STS_ID | (bus->paged ? ZX_STS_PAGED : 0));
        return true;
    }
    if (bus->zxprinter_on && low == ZX_ZXPRINTER_LOW) {
        bus->prn_after_in = true;
        *data = ZX_ZXPRINTER_READ;
        return true;
    }
    if (bus->kempston_on && (low & ZX_KEMPSTON_MASK) == ZX_KEMPSTON_MATCH) {
        *data = bus->joystick;
        return true;
    }
    return false;
}

/* The ZX Printer's dots: each OUT that follows an IN is one, 256 to a row. */
ZX_INLINE enum zx_event zx_zxprinter_write(zx_bus_t *bus, uint8_t data)
{
    bool dot = bus->prn_after_in;
    uint8_t head = bus->prn_head;
    volatile uint8_t *row = bus->prn_rows[head];   /* volatile: GCC would call memset */

    bus->prn_after_in = false;
    if (data & ZX_ZXPRN_STOP) {
        bus->prn_dot = 0;
        return ZX_EV_ZXSTOP;
    }
    if (!dot)
        return ZX_EV_NONE;
    if (bus->prn_dot == 0) {
        for (unsigned idx = 0; idx < ZX_PRN_ROW_BYTES; idx++)
            row[idx] = 0;
    }
    if (data & ZX_ZXPRN_STYLUS)
        row[bus->prn_dot >> 3] |= (uint8_t)(0x80u >> (bus->prn_dot & 7));
    if (++bus->prn_dot < ZX_PRN_ROW_BYTES * 8)
        return ZX_EV_NONE;
    bus->prn_dot = 0;
    if ((uint8_t)((head + 1u) & (ZX_PRN_ROWS - 1u)) == bus->prn_tail)
        return ZX_EV_NONE;             /* core0 fell behind: the row is lost */
    bus->prn_head = (uint8_t)((head + 1u) & (ZX_PRN_ROWS - 1u));
    return ZX_EV_ZXROW;
}

ZX_INLINE enum zx_event zx_sn_write(zx_bus_t *bus, uint16_t port, uint8_t data)
{
    switch (port) {
    case ZX_PORT_SN_PAGE_A:
        zx_select(bus, 1, data);
        return ZX_EV_NONE;
    case ZX_PORT_SN_PAGE_B:
        zx_select(bus, 2, data);
        return ZX_EV_NONE;
    case ZX_PORT_SN_TRAP:
        if (bus->sn_trap_high)
            bus->sn_trap_addr = (uint16_t)((bus->sn_trap_addr & 0x00FF) | (data << 8));
        else
            bus->sn_trap_addr = (uint16_t)((bus->sn_trap_addr & 0xFF00) | data);
        bus->sn_trap_high = !bus->sn_trap_high;
        return ZX_EV_NONE;
    case ZX_PORT_SN_CONTROL:
        bus->sn_trap_on = (data & ZX_SN_CTL_TRAP) != 0;
        if (data & ZX_SN_CTL_PAGEIN) {
            bus->paged = true;
            bus->io_paged = true;
        } else if (bus->io_paged) {
            bus->paged = false;
            bus->io_paged = false;
        }
        return ZX_EV_SN_CONTROL;
    default:
        return ZX_EV_NONE;
    }
}

ZX_INLINE enum zx_event zx_native_write(zx_bus_t *bus, uint16_t port, uint8_t data)
{
    switch (port) {
    case ZX_PORT_PAGE_A:
        zx_select(bus, 1, data);
        return ZX_EV_NONE;
    case ZX_PORT_PAGE_B:
        zx_select(bus, 2, data);
        return ZX_EV_NONE;
    case ZX_PORT_CONTROL:
        bus->paged = (data & ZX_CTL_PAGED) != 0;
        bus->io_paged = bus->paged;
        if (data & ZX_CTL_NMI_DONE)
            bus->nmi_pending = false;
        return ZX_EV_NONE;
    case ZX_PORT_PRINTER:
        return ZX_EV_PRINTER;
    default:
        return ZX_EV_NONE;
    }
}

ZX_INLINE enum zx_event zx_io_write(zx_bus_t *bus, uint16_t port, uint8_t data)
{
#if FUJIZX_HARLEQUIN
    enum zx_event event = ZX_EV_NONE;

    if (!(port & 1))
        bus->border = data & 0x07;     /* the ULA answers every even port */
    if ((port & ZX_AY_PORT_MASK) == ZX_AY_PORT_MATCH)
        event = zx_ay_port_write(bus, port, data);
    else if (!(port & ZX_AY_PORT_MASK))
        zx_paging_write(bus, port, data);
    if (!(port & 1) || !(port & 2) || bus->card_off)
        return event;
#else
    if (!(port & 1)) {
        bus->border = data & 0x07;     /* the ULA answers every even port */
        return ZX_EV_NONE;
    }
    if (!(port & 2)) {
        zx_paging_write(bus, port, data);
        return ZX_EV_NONE;
    }
#endif
    if (bus->zxprinter_on && (uint8_t)port == ZX_ZXPRINTER_LOW)
        return zx_zxprinter_write(bus, data);
    if (bus->mode == ZX_MODE_SPECTRANET)
        return zx_sn_write(bus, port, data);
    /* A cartridge may page the mailbox in too: a FujiNet-aware client is one. */
    return zx_native_write(bus, port, data);
}

/* --------------------------------------------------------------------------
 * /RESET: the Z80 starts at 0x0000; where depends on the mode and core0's choice.
 * -------------------------------------------------------------------------- */
ZX_INLINE void zx_bus_reset(zx_bus_t *bus)
{
#if FUJIZX_HARLEQUIN
    volatile uint8_t *ay_regs = bus->ay_regs;   /* volatile: GCC would call memset */

    bus->ay_select = 0;                /* the AY's /RESET is the Z80's: every register 0 */
    for (unsigned reg = 0; reg < ZX_AY_REGS; reg++)
        ay_regs[reg] = 0;
#endif
    bus->port7ffd = 0;
    bus->port1ffd = 0;
    zx_rom_update(bus);
    bus->leave_after = false;
    bus->nmi_pending = false;
    bus->io_paged = false;
    bus->sn_trap_on = false;
    bus->sn_trap_high = false;
    bus->prn_after_in = false;
    bus->prn_dot = 0;
    bus->last_opcode = 0;
    bus->boot_count = 0;
    if (bus->mode == ZX_MODE_CARTRIDGE) {
        bus->paged = true;
        for (unsigned slot = 0; slot < ZX_SLOTS; slot++)
            zx_select(bus, slot, (uint8_t)(ZX_PAGE_STAGE + slot));
        return;
    }
    bus->paged = bus->mode == ZX_MODE_SPECTRANET || bus->reset_paged;
#if FUJIZX_HARLEQUIN
    if (bus->card_off)
        bus->paged = false;
#endif
    zx_select(bus, 0, ZX_PAGE_ROM);
    zx_select(bus, 1, ZX_PAGE_ROM + 1);
    zx_select(bus, 2, ZX_PAGE_ROM + 2);
    zx_select(bus, 3, ZX_PAGE_RAM);
}

#endif /* ZX_CARD_H */
