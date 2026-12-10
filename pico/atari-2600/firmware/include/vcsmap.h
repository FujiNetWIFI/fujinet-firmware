/* vcsmap.h -- the 2600 cartridge boards a booted game can need. Static inline so core1,
 * the MAME device and the host tests compile one implementation; test_vcsmap.c checks it
 * against MAME's own handlers, and E7 at 8K and 12K, which MAME doesn't map, against Stella's
 * CartE7. Only boards MAME implements are here.
 */

#ifndef VCSMAP_H
#define VCSMAP_H

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "vcsar.h"
#include "vcsarbios.h"
#include "vcsdpc.h"

typedef enum {
    VCSMAP_NONE = 0,
    VCSMAP_FUJI,        /* our own: banked low 2K, fixed high 2K            */
    VCSMAP_FLAT,        /* 2K (mirrored into 4K) or plain 4K                */
    VCSMAP_F8,          /* 8K, 2 banks,  hotspots $1FF8-$1FF9               */
    VCSMAP_F6,          /* 16K, 4 banks, $1FF6-$1FF9                        */
    VCSMAP_F4,          /* 32K, 8 banks, $1FF4-$1FFB                        */
    VCSMAP_FA,          /* 12K, 3 banks, $1FF8-$1FFA, + 256 bytes of RAM    */
    VCSMAP_E0,          /* 8K in 1K slices; the top slice is fixed          */
    VCSMAP_UA,          /* 8K, 2 banks, switched from $0200-$027F           */
    VCSMAP_FE,          /* 8K, 2 banks, chosen by D5 of the NEXT access     */
    VCSMAP_CV,          /* 2K + 1K of RAM                                   */
    VCSMAP_3F,          /* 2K banks, the low one picked by a store to $003F */
    VCSMAP_E7,          /* 8-16K in 2K banks + 2K of RAM (M Network)        */
    VCSMAP_F8SW,        /* F8 that starts in bank 1 (the Snow White proto)  */
    VCSMAP_F0,          /* 64K, 16 banks; each access to $1FF0 steps on     */
    VCSMAP_DPC,         /* Pitfall II: F8 + the DPC chip at $1000-$107F     */
    VCSMAP_AR,          /* the Supercharger: 6K of RAM, a BIOS, tape loads  */
    VCSMAP_NKINDS
} vcsmap_kind_t;

#define VCSMAP_RAM_MAX 2048u

/* A wport entry for a hybrid's mailbox pages: past the RAM, so the bus loop tells them apart. */
#define VCSMAP_WPORT_MAILBOX (VCSMAP_RAM_MAX + 1u)

/* One state of the board as the game loop sees it, per 128-byte block of $1000-$1FFF: where a
 * read comes from, and the RAM offset a store lands at, plus one, or 0 where the board takes
 * no store. */
typedef struct {
    const uint8_t *read[32];
    uint16_t wport[32];
} vcsmap_layout_t;

#define VCSMAP_LAYOUTS 32u      /* E7: 8 ROM banks x 4 RAM banks; 3F: 64K in 2K banks */

typedef struct {
    vcsmap_kind_t kind;
    const uint8_t *rom;
    uint32_t rom_size;

    uint8_t bank;               /* F8/F6/F4/FA/UA/FE/3F/E7/F0 */
    uint8_t slot[3];            /* E0; slot[0] is E7's 256-byte RAM bank */
    bool superchip;             /* the 128-byte Super Chip is fitted */
    bool watch_low;             /* the board switches on addresses below $1000 */

    /* Every state the board can switch to, built on core0 before the swap: a switch on
     * core1 only moves `live`, as rebuilding a layout there takes longer than the bus
     * allows. E0's slots make 512 states, so E0 runs in layout[0] and copies a slot's
     * blocks in from layout[1 + slice], which has that slice in every slot. */
    vcsmap_layout_t layout[VCSMAP_LAYOUTS];
    const vcsmap_layout_t *live;

    /* FE: an access to $01FE arms it; bit 5 of the next access picks the bank. */
    bool fe_trigger;

    /* Plus a block where a mailbox store lands if a loop takes it for a RAM store. */
    uint8_t ram[VCSMAP_RAM_MAX + 0x80u];

    uint8_t f0_top[16][128];    /* F0's top block in each bank, with $1FEC reading the bank */
    vcsdpc_t dpc;               /* Pitfall II's chip, served by its own loop */
    vcsar_t supercharger;       /* the Supercharger, served by its own loop */

    /* A hybrid's (fuji_mailbox.h, FN_R_BOARD): the window's upper half, served for the last
     * bank's. NULL for any other image. */
    const uint8_t *mailbox;
} vcsmap_t;

/* Which sizes each scheme accepts. MAME's own cartridge whitelist is stricter
 * still; tools/checkrom.py enforces ours. */
static inline uint32_t vcsmap_banks(vcsmap_kind_t k)
{
    switch (k) {
    case VCSMAP_F8: case VCSMAP_F8SW: case VCSMAP_UA: case VCSMAP_FE: return 2;
    case VCSMAP_F6: return 4;
    case VCSMAP_F4: return 8;
    case VCSMAP_FA: return 3;
    case VCSMAP_F0: return 16;
    case VCSMAP_E0: return 8;       /* 1K slices, not 4K banks */
    default:        return 1;
    }
}

static inline void vcsmap_reset(vcsmap_t *m)
{
    m->bank = 0;
    m->slot[0] = m->slot[1] = m->slot[2] = 0;
    m->fe_trigger = false;
    memset(m->ram, 0, sizeof m->ram);
}

/* Make $base..$base+len-1 (whole 128-byte blocks) a write port onto RAM from `ram` up. */
static inline void vcsmap_set_wport(vcsmap_layout_t *lay, uint32_t base, uint32_t len,
                                    uint32_t ram)
{
    uint32_t block;

    for (block = (base >> 7) & 31u; len >= 0x80u; block++, len -= 0x80u, ram += 0x80u)
        lay->wport[block] = (uint16_t)(ram + 1u);
}

/* What an image too short for the board reads as. */
static const uint8_t vcsmap_open_bus[128] = {
    0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
    0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
    0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
    0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
    0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
    0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
    0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
    0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
};

/* Blocks `first` on read ROM from offset `off` up, wrapping as vcsmap_rom() does. */
static inline void vcsmap_point_rom(const vcsmap_t *map, vcsmap_layout_t *lay, unsigned first,
                                    unsigned count, uint32_t off)
{
    for (; count; count--, first++, off += 0x80u)
        lay->read[first] = (map->rom && map->rom_size)
                               ? map->rom + off % map->rom_size : vcsmap_open_bus;
}

static inline void vcsmap_point_ram(vcsmap_t *map, vcsmap_layout_t *lay, unsigned first,
                                    unsigned count, uint32_t off)
{
    for (; count; count--, first++, off += 0x80u)
        lay->read[first] = map->ram + off;
}

/* A hybrid's FujiNet bank: $1800-$1FFF from the window, whose top page holds the bank's own
 * tail, and the write pages never driven. */
static inline void vcsmap_lay_out_mailbox(const vcsmap_t *map, vcsmap_layout_t *lay)
{
    unsigned block;

    for (block = 16; block < 32; block++)
        lay->read[block] = map->mailbox + (block - 16u) * 0x80u;
    for (block = 26; block < 30; block++) {         /* $1D00-$1EFF */
        lay->read[block] = vcsmap_open_bus;
        lay->wport[block] = VCSMAP_WPORT_MAILBOX;
    }
}

/* Fill `lay` for `kind` in ROM bank `bank` (E7: with RAM bank `ram_bank`; E0: `bank` in every
 * slot). The cases mirror vcsmap_peek()'s, which test_vcsmap checks it against. */
static inline void vcsmap_lay_out(vcsmap_t *map, vcsmap_kind_t kind, vcsmap_layout_t *lay,
                                  uint32_t bank, uint32_t ram_bank)
{
    uint32_t last;

    memset(lay->wport, 0, sizeof lay->wport);
    switch (kind) {
    case VCSMAP_FLAT:
        vcsmap_point_rom(map, lay, 0, 32, 0);       /* a 2K image wraps into its mirror */
        break;
    case VCSMAP_CV:
        vcsmap_point_ram(map, lay, 0, 8, 0);
        vcsmap_point_rom(map, lay, 8, 8, 0x400u);
        vcsmap_point_rom(map, lay, 16, 16, 0);
        vcsmap_set_wport(lay, 0x1400u, 0x400u, 0);
        break;
    case VCSMAP_F8:
    case VCSMAP_F8SW:
    case VCSMAP_F6:
    case VCSMAP_F4:
    case VCSMAP_UA:
    case VCSMAP_FE:
    case VCSMAP_DPC:            /* its registers are vcs_serve_dpc()'s, not the layout's */
        vcsmap_point_rom(map, lay, 0, 32, bank * 0x1000u);
        if (map->superchip && kind != VCSMAP_UA && kind != VCSMAP_FE) {
            vcsmap_point_ram(map, lay, 1, 1, 0);    /* Super Chip reads at $1080 */
            vcsmap_set_wport(lay, 0x1000u, 0x80u, 0);
        }
        if (map->mailbox && bank == vcsmap_banks(kind) - 1u)
            vcsmap_lay_out_mailbox(map, lay);
        break;
    case VCSMAP_FA:
        vcsmap_point_rom(map, lay, 0, 32, bank * 0x1000u);
        vcsmap_point_ram(map, lay, 2, 2, 0);        /* CBS RAM+ reads at $1100 */
        vcsmap_set_wport(lay, 0x1000u, 0x100u, 0);
        break;
    case VCSMAP_E0:
        vcsmap_point_rom(map, lay, 0, 8, bank * 0x400u);
        vcsmap_point_rom(map, lay, 8, 8, bank * 0x400u);
        vcsmap_point_rom(map, lay, 16, 8, bank * 0x400u);
        vcsmap_point_rom(map, lay, 24, 8, 7u * 0x400u);
        break;
    case VCSMAP_3F:
        vcsmap_point_rom(map, lay, 0, 16, bank * 0x800u);
        vcsmap_point_rom(map, lay, 16, 16, map->rom_size - 0x800u);
        break;
    case VCSMAP_E7:
        /* RAM at $1400 and its port at $1000 come with the last bank; the 256-byte bank
         * reads at $1900 and takes stores at $1800 always. */
        last = (map->rom_size >> 11) - 1u;
        vcsmap_point_rom(map, lay, 0, 16, bank * 0x800u);
        if (bank == last) {
            vcsmap_point_ram(map, lay, 8, 8, 0x400u);
            vcsmap_set_wport(lay, 0x1000u, 0x400u, 0x400u);
        }
        vcsmap_point_rom(map, lay, 16, 16, last * 0x800u);
        vcsmap_point_ram(map, lay, 18, 2, ram_bank * 0x100u);
        vcsmap_set_wport(lay, 0x1800u, 0x100u, ram_bank * 0x100u);
        break;
    case VCSMAP_F0:
        vcsmap_point_rom(map, lay, 0, 32, bank * 0x1000u);
        memcpy(map->f0_top[bank], lay->read[31], sizeof map->f0_top[bank]);
        map->f0_top[bank][0x6Cu] = (uint8_t)bank;   /* $1FEC */
        lay->read[31] = map->f0_top[bank];
        break;
    default:
        vcsmap_point_rom(map, lay, 0, 32, 0);
        break;
    }
}

/* How many layouts `kind` needs: every state its hotspots can reach, whatever the image's
 * size, so a hint naming a bigger board than the image still has somewhere to go. */
static inline uint32_t vcsmap_states(const vcsmap_t *map, vcsmap_kind_t kind)
{
    switch (kind) {
    case VCSMAP_F8: case VCSMAP_F8SW: case VCSMAP_UA: case VCSMAP_FE: case VCSMAP_DPC: return 2;
    case VCSMAP_F6: return 4;
    case VCSMAP_F4: return 8;
    case VCSMAP_FA: return 3;
    case VCSMAP_E0: return 9;
    case VCSMAP_3F: return map->rom_size >> 11;    /* vcs_gate(): 2K steps up to 64K */
    case VCSMAP_E7: return 32;
    case VCSMAP_F0: return 16;
    default:        return 1;
    }
}

/* Point the game loop at the layout for the board's state. */
static inline void vcsmap_go(vcsmap_t *map)
{
    uint32_t state = map->bank;

    if (map->kind == VCSMAP_E7)
        state = (state << 2) + map->slot[0];
    map->live = &map->layout[state];
}

/* The byte core1 drives at an address with A12 high: one load through the table. */
static inline uint8_t vcsmap_read(const vcsmap_t *map, uint32_t addr)
{
    return map->live->read[(addr >> 7) & 31u][addr & 0x7Fu];
}

/* Everything up to the swap, on core0. It can run while a FUJI map is live: that one reads
 * none of this. `mailbox` is a hybrid's window half, else NULL. */
static inline void vcsmap_prepare(vcsmap_t *map, const uint8_t *rom, uint32_t len,
                                  vcsmap_kind_t kind, bool superchip, const uint8_t *mailbox)
{
    uint32_t state, states;

    map->rom = rom;
    map->rom_size = len;
    map->superchip = superchip;
    map->mailbox = mailbox;
    vcsmap_reset(map);
    if (kind == VCSMAP_DPC)
        vcsdpc_reset(&map->dpc, rom + 0x2000u);
    else if (kind == VCSMAP_AR)
        vcsar_reset(&map->supercharger, rom, len / VCSAR_LOAD_SIZE, vcsar_bios);
    states = vcsmap_states(map, kind);
    for (state = 0; state < states; state++) {
        if (kind == VCSMAP_E7)
            vcsmap_lay_out(map, kind, &map->layout[state], state >> 2, state & 3u);
        else if (kind == VCSMAP_E0)
            vcsmap_lay_out(map, kind, &map->layout[state], state ? state - 1u : 0u, 0);
        else
            vcsmap_lay_out(map, kind, &map->layout[state], state, 0);
    }
}

static inline void vcsmap_set_kind(vcsmap_t *map, vcsmap_kind_t kind)
{
    /* UA and FE switch on addresses below A12, which never select the cart; the bus
     * loop and the MAME model skip those unless told to watch. */
    map->watch_low = (kind == VCSMAP_UA || kind == VCSMAP_FE || kind == VCSMAP_3F
                      || kind == VCSMAP_AR);
    /* MAME starts 3F on its last bank, and Snow White on bank 1. */
    if (kind == VCSMAP_3F)
        map->bank = (uint8_t)((map->rom_size >> 11) - 1u);
    else if (kind == VCSMAP_F8SW)
        map->bank = 1;
    map->kind = kind;
    vcsmap_go(map);
}

/* Where a store to `addr` lands in the board's RAM, plus one, or 0 if it is not a write port.
 * A table load and a test: core1 asks on every access a booted game makes. */
static inline uint32_t vcsmap_wport(const vcsmap_t *map, uint32_t addr)
{
    uint32_t block = map->live->wport[(addr >> 7) & 31u];

    return block ? block + (addr & 0x7Fu) : 0u;
}

/* Does an access below A12 need the byte on the bus? An armed FE board's $01FF does, and a
 * 3F board's $003F, whose store carries the bank. UA switches, and FE arms, on the address
 * alone, so the bus loop can act on those while the access is still running instead of after
 * it. */
static inline bool vcsmap_low_needs_bus(const vcsmap_t *map, uint32_t addr)
{
    return (map->fe_trigger && addr == 0x01FFu)
        || (addr == 0x003Fu && map->kind == VCSMAP_3F);
}

static inline void vcsmap_init(vcsmap_t *map, vcsmap_kind_t kind,
                               const uint8_t *rom, uint32_t len, bool superchip)
{
    vcsmap_prepare(map, rom, len, kind, superchip, NULL);
    vcsmap_set_kind(map, kind);
}

/* A byte of ROM, with the 2K mirror the small carts rely on. */
static inline uint8_t vcsmap_rom(const vcsmap_t *m, uint32_t off)
{
    if (!m->rom || m->rom_size == 0)
        return 0xFFu;
    return m->rom[off % m->rom_size];
}

/* E7's $1FE0-$1FE7: ROM bank `pick` of the 16K layout, or with $1FE7 its 1K of RAM. Smaller
 * images map as Stella's CartE7 does: 12K drops two banks and aliases them, and 8K is the top
 * half, answering only $1FE4-$1FE7. */
static inline void vcsmap_e7_select(vcsmap_t *map, uint32_t pick)
{
    uint32_t banks = map->rom_size >> 11;

    if (banks == 4) {
        if (pick < 4u)
            return;
        pick -= 4u;
    } else if (banks == 6 && pick >= 2u) {
        pick -= 2u;
    }
    map->bank = (uint8_t)pick;
}

/* The byte the cart drives at `addr`, from the state as it stands, or -1 below $1000. */
static inline int vcsmap_peek(const vcsmap_t *map, uint16_t addr)
{
    addr &= 0x1FFFu;
    int out = -1;

    if (addr & 0x1000u) {
        switch (map->kind) {
        case VCSMAP_FUJI:
            return -1;              /* served by vcs_cart.h, not here */

        case VCSMAP_FLAT:
            out = vcsmap_rom(map, (uint32_t)(addr & 0x0FFFu));
            break;

        case VCSMAP_CV:
            /* RAM reads at $1000-$13FF only; its mirror at $1800 still reads ROM,
             * as MAME installs it. */
            if (addr <= 0x13FFu)
                out = map->ram[addr - 0x1000u];
            else
                out = vcsmap_rom(map, (uint32_t)(addr & 0x07FFu));
            break;

        case VCSMAP_F8:
        case VCSMAP_F8SW:
        case VCSMAP_F6:
        case VCSMAP_F4:
        case VCSMAP_FA:
            /* Super Chip: read $1080-$10FF, write $1000-$107F. FA's 256 bytes: $1100/$1000. A
             * hybrid's FujiNet bank: the mailbox above $1800, its write pages undriven. */
            if (map->mailbox && addr >= 0x1800u && map->bank == vcsmap_banks(map->kind) - 1u)
                out = (addr >= 0x1D00u && addr <= 0x1EFFu) ? 0xFF : map->mailbox[addr - 0x1800u];
            else if (map->kind == VCSMAP_FA && addr >= 0x1100u && addr <= 0x11FFu)
                out = map->ram[addr - 0x1100u];
            else if (map->kind != VCSMAP_FA && map->superchip
                     && addr >= 0x1080u && addr <= 0x10FFu)
                out = map->ram[addr - 0x1080u];
            else
                out = vcsmap_rom(map, (uint32_t)map->bank * 0x1000u + (addr & 0x0FFFu));
            break;

        case VCSMAP_E0:
            /* The top slot is always slice 7, so a console RESET finds $1FFC. */
            if (addr < 0x1400u)
                out = vcsmap_rom(map, (uint32_t)map->slot[0] * 0x400u + (addr & 0x3FFu));
            else if (addr < 0x1800u)
                out = vcsmap_rom(map, (uint32_t)map->slot[1] * 0x400u + (addr & 0x3FFu));
            else if (addr < 0x1C00u)
                out = vcsmap_rom(map, (uint32_t)map->slot[2] * 0x400u + (addr & 0x3FFu));
            else
                out = vcsmap_rom(map, 7u * 0x400u + (addr & 0x3FFu));
            break;

        case VCSMAP_UA:
        case VCSMAP_FE:
            out = vcsmap_rom(map, (uint32_t)map->bank * 0x1000u + (addr & 0x0FFFu));
            break;

        case VCSMAP_E7: {
            /* MAME's layout: the 1K of RAM at ram + $400, the 256-byte banks below it. The
             * last bank doubles as "RAM selected" and as the fixed $1A00-$1FFF. */
            uint32_t last = (map->rom_size >> 11) - 1u;

            if (addr >= 0x1900u && addr <= 0x19FFu)
                out = map->ram[(uint32_t)map->slot[0] * 0x100u + (addr & 0xFFu)];
            else if (addr >= 0x1800u)
                out = vcsmap_rom(map, last * 0x800u + (addr & 0x07FFu));
            else if (map->bank == last && addr >= 0x1400u)
                out = map->ram[0x400u + (addr & 0x3FFu)];
            else
                out = vcsmap_rom(map, (uint32_t)map->bank * 0x800u + (addr & 0x07FFu));
            break;
        }

        case VCSMAP_DPC:
            /* MAME's DPC answers reads at $1000-$103F and takes stores at $1040-$107F. */
            if (addr < 0x1040u)
                out = map->dpc.out[addr & 0x3Fu];
            else
                out = vcsmap_rom(map, (uint32_t)map->bank * 0x1000u + (addr & 0x0FFFu));
            break;

        case VCSMAP_F0:
            /* MAME's DC board answers $1FEC with the bank it is on. */
            if (addr == 0x1FECu)
                out = map->bank;
            else
                out = vcsmap_rom(map, (uint32_t)map->bank * 0x1000u + (addr & 0x0FFFu));
            break;

        case VCSMAP_3F:
            /* The selected bank low, the last one high. */
            if (addr < 0x1800u)
                out = vcsmap_rom(map, (uint32_t)map->bank * 0x800u + (addr & 0x07FFu));
            else
                out = vcsmap_rom(map, map->rom_size - 0x800u + (addr & 0x07FFu));
            break;

        default:
            return -1;
        }
    }

    return out;
}

/* An access's side effects: the bank switches. They follow the byte (`out`, or -1 below
 * $1000), as MAME's taps run after the read (emumem_het.cpp), so a hotspot returns the byte
 * from the bank live before it; several games read their hotspot for data. `data` is the bus,
 * for FE. core1 runs this once the byte is out. */
static inline void vcsmap_touch(vcsmap_t *map, uint16_t addr, int out, uint8_t data)
{
    addr &= 0x1FFFu;

    switch (map->kind) {
    case VCSMAP_F8:
    case VCSMAP_F8SW:
        if (addr >= 0x1FF8u && addr <= 0x1FF9u) map->bank = (uint8_t)(addr - 0x1FF8u);
        break;
    case VCSMAP_F6:
        if (addr >= 0x1FF6u && addr <= 0x1FF9u) map->bank = (uint8_t)(addr - 0x1FF6u);
        break;
    case VCSMAP_F4:
        if (addr >= 0x1FF4u && addr <= 0x1FFBu) map->bank = (uint8_t)(addr - 0x1FF4u);
        break;
    case VCSMAP_FA:
        if (addr >= 0x1FF8u && addr <= 0x1FFAu) map->bank = (uint8_t)(addr - 0x1FF8u);
        break;
    case VCSMAP_E0:
        if (addr >= 0x1FE0u && addr <= 0x1FF7u) {
            uint32_t slot = (addr - 0x1FE0u) >> 3, slice = addr & 7u;

            map->slot[slot] = (uint8_t)slice;
            memcpy(&map->layout[0].read[slot * 8u], &map->layout[1u + slice].read[slot * 8u],
                   8u * sizeof map->layout[0].read[0]);
        }
        break;
    case VCSMAP_UA:
        if (addr >= 0x0200u && addr <= 0x027Fu)
            map->bank = (uint8_t)((addr >> 6) & 1u);
        break;
    case VCSMAP_FE:
        /* For a cart read the next access's byte is the one just returned. MAME skips the
         * first $01FE, which its CPU reads during reset; a game here starts from the swap
         * stub's JMP ($1FFC), with no reset, so every one counts. */
        if (map->fe_trigger && (addr == 0x01FFu || (addr & 0x1000u))) {
            uint8_t d = (out >= 0) ? (uint8_t)out : data;
            map->bank = (uint8_t)((d & 0x20u) ? 0u : 1u);
            map->fe_trigger = false;
        }
        if (addr == 0x01FEu)
            map->fe_trigger = true;
        break;
    case VCSMAP_E7:
        if (addr >= 0x1FE0u && addr <= 0x1FE7u)
            vcsmap_e7_select(map, addr - 0x1FE0u);
        else if (addr >= 0x1FE8u && addr <= 0x1FEBu)
            map->slot[0] = (uint8_t)(addr - 0x1FE8u);
        break;
    case VCSMAP_DPC:
        if (addr >= 0x1000u && addr < 0x1040u)
            vcsdpc_read_done_call(&map->dpc, addr & 0x3Fu);
        else if (addr >= 0x1FF8u && addr <= 0x1FF9u)
            map->bank = (uint8_t)(addr - 0x1FF8u);
        break;
    case VCSMAP_F0:
        if (addr == 0x1FF0u)
            map->bank = (uint8_t)((map->bank + 1u) & 0x0Fu);
        break;
    case VCSMAP_3F:
        /* MAME and Stella take a write anywhere in $00-$3F, but with no R/W line the cart
         * would take the game's TIA reads there too; Tigervision games store to $3F, and
         * PlusCart found the wide decode failed on a 7800. So $3F alone. */
        if (addr == 0x003Fu)
            map->bank = (uint8_t)(data & ((map->rom_size >> 11) - 1u));
        break;
    default:
        return;
    }
    vcsmap_go(map);
}

/* One access, byte and side effects. Every classic mapper switches on a read, so `commit`
 * keeps a debugger peek from moving the bank: MAME passes !side_effects_disabled(). */
static inline int vcsmap_serve(vcsmap_t *map, uint16_t addr, uint8_t data, bool commit)
{
    if (map->kind == VCSMAP_AR) {
        /* The Supercharger acts before it answers, as Stella's does, and counts every access. */
        addr &= 0x1FFFu;
        if (!commit)
            return (addr & 0x1000u) ? map->supercharger.slot[(addr >> 11) & 1u][addr & 0x07FFu] : -1;
        vcsar_bus(&map->supercharger, addr);
        return (addr & 0x1000u) ? vcsar_access(&map->supercharger, addr) : -1;
    }

    int out = vcsmap_peek(map, addr);

    if (commit)
        vcsmap_touch(map, addr, out, data);
    return out;
}

/* A store: the hotspots fire as for a read (there is no R/W line), and a write port takes
 * the byte. */
static inline void vcsmap_write(vcsmap_t *m, uint16_t addr, uint8_t data,
                                bool commit)
{
    uint16_t a = (uint16_t)(addr & 0x1FFFu);
    uint32_t store;

    if (m->kind == VCSMAP_AR) {
        uint16_t before = m->supercharger.last;

        if (!commit)
            return;
        vcsar_bus(&m->supercharger, a);
        if (vcsar_is_request(&m->supercharger, a, before))
            vcsar_load(&m->supercharger, data);
        else if (a & 0x1000u)
            (void)vcsar_access(&m->supercharger, a);
        return;
    }
    if (m->kind == VCSMAP_DPC && a >= 0x1000u && a < 0x1080u) {
        /* MAME has no read tap on the DPC's registers, so a store there is only a store. */
        if (commit && a >= 0x1040u)
            vcsdpc_write(&m->dpc, a & 0x3Fu, data);
        return;
    }
    (void)vcsmap_serve(m, a, data, commit);   /* the hotspots, identically */

    if (!(a & 0x1000u) || !commit)
        return;
    store = vcsmap_wport(m, a);
    if (store)
        m->ram[store - 1u] = data;
}

/* The board from size alone, for an image pushed with no mapper= line: the ESP32 sends one
 * for every image it can place, so this is the fallback. */
static inline vcsmap_kind_t vcsmap_detect(const uint8_t *rom, uint32_t len)
{
    (void)rom;
    if (len >= VCSDPC_IMAGE_MIN && len <= VCSDPC_IMAGE_MAX)
        return VCSMAP_DPC;
    if (len && len % VCSAR_LOAD_SIZE == 0u)
        return VCSMAP_AR;

    switch (len) {
    case 2048:  return VCSMAP_FLAT;
    case 4096:  return VCSMAP_FLAT;
    case 8192:  return VCSMAP_F8;
    case 12288: return VCSMAP_FA;
    case 16384: return VCSMAP_F6;
    case 32768: return VCSMAP_F4;
    default:    return VCSMAP_NONE;     /* no board here takes it */
    }
}

/* The scheme a pushed image's .cfg sibling names. Leading blanks, any case, and anything
 * after the name are accepted; an unknown name is a board the cart does not have. */
static inline vcsmap_kind_t vcsmap_from_name(const char *s, unsigned len)
{
    static const struct { const char *n; unsigned l; vcsmap_kind_t k; } tab[] = {
        { "FLAT", 4, VCSMAP_FLAT }, { "2K", 2, VCSMAP_FLAT },
        { "4K", 2, VCSMAP_FLAT },
        { "F8SC", 4, VCSMAP_F8 },   { "F8SW", 4, VCSMAP_F8SW },
        { "F8", 2, VCSMAP_F8 },
        { "F6SC", 4, VCSMAP_F6 },   { "F6", 2, VCSMAP_F6 },
        { "F4SC", 4, VCSMAP_F4 },   { "F4", 2, VCSMAP_F4 },
        { "FA", 2, VCSMAP_FA },     { "E0", 2, VCSMAP_E0 },
        { "UA", 2, VCSMAP_UA },     { "FE", 2, VCSMAP_FE },
        { "CV", 2, VCSMAP_CV },     { "3F", 2, VCSMAP_3F },
        { "E7", 2, VCSMAP_E7 },     { "F0", 2, VCSMAP_F0 },
        { "DPC", 3, VCSMAP_DPC },   { "AR", 2, VCSMAP_AR },
    };
    unsigned i, j, start = 0;

    while (start < len && (s[start] == ' ' || s[start] == '\t'
                           || s[start] == '\r' || s[start] == '\n'))
        start++;

    /* Longest names first, so "F8SC" and "F8SW" are not eaten by "F8". */
    for (i = 0; i < sizeof tab / sizeof tab[0]; i++) {
        if (start + tab[i].l > len)
            continue;
        for (j = 0; j < tab[i].l; j++) {
            char c = s[start + j];
            if (c >= 'a' && c <= 'z')
                c = (char)(c - 'a' + 'A');
            if (c != tab[i].n[j])
                break;
        }
        if (j == tab[i].l)
            return tab[i].k;
    }
    return VCSMAP_NONE;
}

/* Can `kind` serve an image of `len` bytes? DPC reads its display data past the program, and
 * AR copies whole tape loads, so an image named either that falls short is refused. */
static inline bool vcsmap_fits(vcsmap_kind_t kind, uint32_t len)
{
    if (kind == VCSMAP_AR)
        return len && len % VCSAR_LOAD_SIZE == 0u;
    return kind != VCSMAP_DPC || len >= VCSDPC_IMAGE_MIN;
}

/* Does the .cfg name a Super Chip variant? */
static inline bool vcsmap_name_is_sc(const char *s, unsigned len)
{
    unsigned i;
    for (i = 0; i + 1 < len; i++) {
        char a = s[i], b = s[i + 1];
        if (a >= 'a' && a <= 'z') a = (char)(a - 'a' + 'A');
        if (b >= 'a' && b <= 'z') b = (char)(b - 'a' + 'A');
        if (a == 'S' && b == 'C')
            return true;
    }
    return false;
}

static inline const char *vcsmap_name(vcsmap_kind_t k)
{
    switch (k) {
    case VCSMAP_FUJI: return "FUJI";
    case VCSMAP_FLAT: return "FLAT";
    case VCSMAP_F8:   return "F8";
    case VCSMAP_F6:   return "F6";
    case VCSMAP_F4:   return "F4";
    case VCSMAP_FA:   return "FA";
    case VCSMAP_E0:   return "E0";
    case VCSMAP_UA:   return "UA";
    case VCSMAP_FE:   return "FE";
    case VCSMAP_CV:   return "CV";
    case VCSMAP_3F:   return "3F";
    case VCSMAP_E7:   return "E7";
    case VCSMAP_F8SW: return "F8SW";
    case VCSMAP_F0:   return "F0";
    case VCSMAP_DPC:  return "DPC";
    case VCSMAP_AR:   return "AR";
    default:          return "none";
    }
}

#endif /* VCSMAP_H */
