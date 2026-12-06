/* vcsmap.h -- the 2600 cartridge boards a booted game can need. Static inline so core1,
 * the MAME device and the host tests compile one implementation; test_vcsmap.c checks it
 * against MAME's own handlers. Only schemes MAME implements are here, since nothing else
 * could be verified; 3E/3F are out because they would put data-bus sampling below $1000
 * in every game's serve path.
 */

#ifndef VCSMAP_H
#define VCSMAP_H

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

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
    VCSMAP_NKINDS
} vcsmap_kind_t;

#define VCSMAP_RAM_MAX 1024u

typedef struct {
    vcsmap_kind_t kind;
    const uint8_t *rom;
    uint32_t rom_size;

    uint8_t bank;               /* F8/F6/F4/FA/UA/FE */
    uint8_t slot[3];            /* E0 */
    bool superchip;             /* the 128-byte Super Chip is fitted */
    bool watch_low;             /* the board switches on addresses below $1000 */

    /* The RAM write ports, where the board takes stores and never answers, so the cart
     * samples instead of driving. One entry per 128-byte block of $1000-$1FFF: the RAM
     * offset a store there lands at, plus one, or 0 where there is no port. */
    uint16_t wport[32];

    /* FE: an access to $01FE arms it; bit 5 of the next access picks the bank. */
    bool fe_trigger;

    uint8_t ram[VCSMAP_RAM_MAX];
} vcsmap_t;

/* Which sizes each scheme accepts. MAME's own cartridge whitelist is stricter
 * still; tools/checkrom.py enforces ours. */
static inline uint32_t vcsmap_banks(vcsmap_kind_t k)
{
    switch (k) {
    case VCSMAP_F8: case VCSMAP_UA: case VCSMAP_FE: return 2;
    case VCSMAP_F6: return 4;
    case VCSMAP_F4: return 8;
    case VCSMAP_FA: return 3;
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
static inline void vcsmap_set_wport(vcsmap_t *map, uint32_t base, uint32_t len, uint32_t ram)
{
    uint32_t block;

    for (block = (base >> 7) & 31u; len >= 0x80u; block++, len -= 0x80u, ram += 0x80u)
        map->wport[block] = (uint16_t)(ram + 1u);
}

/* vcsmap_init() less the kind, so it can run while a FUJI map is live: that one reads none
 * of this. */
static inline void vcsmap_prepare(vcsmap_t *map, const uint8_t *rom, uint32_t len,
                                  bool superchip)
{
    map->rom = rom;
    map->rom_size = len;
    map->superchip = superchip;
    vcsmap_reset(map);
}

static inline void vcsmap_set_kind(vcsmap_t *map, vcsmap_kind_t kind)
{
    /* UA and FE switch on addresses below A12, which never select the cart; the bus
     * loop and the MAME model skip those unless told to watch. */
    map->watch_low = (kind == VCSMAP_UA || kind == VCSMAP_FE);
    memset(map->wport, 0, sizeof map->wport);
    if (kind == VCSMAP_FA)
        vcsmap_set_wport(map, 0x1000u, 0x100u, 0);
    else if (kind == VCSMAP_CV)
        vcsmap_set_wport(map, 0x1400u, 0x400u, 0);
    else if (map->superchip
             && (kind == VCSMAP_F8 || kind == VCSMAP_F6 || kind == VCSMAP_F4))
        vcsmap_set_wport(map, 0x1000u, 0x80u, 0);
    map->kind = kind;
}

/* Where a store to `addr` lands in the board's RAM, plus one, or 0 if it is not a write port.
 * A table load and a test: core1 asks on every access a booted game makes. */
static inline uint32_t vcsmap_wport(const vcsmap_t *map, uint32_t addr)
{
    uint32_t block = map->wport[(addr >> 7) & 31u];

    return block ? block + (addr & 0x7Fu) : 0u;
}

/* Does an access below A12 need the byte on the bus? Only an armed FE board's $01FF does:
 * UA switches, and FE arms, on the address alone, so the bus loop can act on those while the
 * access is still running instead of after it. */
static inline bool vcsmap_low_needs_bus(const vcsmap_t *map, uint32_t addr)
{
    return map->fe_trigger && addr == 0x01FFu;
}

static inline void vcsmap_init(vcsmap_t *map, vcsmap_kind_t kind,
                               const uint8_t *rom, uint32_t len, bool superchip)
{
    vcsmap_prepare(map, rom, len, superchip);
    vcsmap_set_kind(map, kind);
}

/* A byte of ROM, with the 2K mirror the small carts rely on. */
static inline uint8_t vcsmap_rom(const vcsmap_t *m, uint32_t off)
{
    if (!m->rom || m->rom_size == 0)
        return 0xFFu;
    return m->rom[off % m->rom_size];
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
        case VCSMAP_F6:
        case VCSMAP_F4:
        case VCSMAP_FA:
            /* Super Chip: read $1080-$10FF, write $1000-$107F. FA's 256 bytes: $1100/$1000. */
            if (map->kind == VCSMAP_FA && addr >= 0x1100u && addr <= 0x11FFu)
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
        if (addr >= 0x1FE0u && addr <= 0x1FE7u)      map->slot[0] = (uint8_t)(addr & 7u);
        else if (addr >= 0x1FE8u && addr <= 0x1FEFu) map->slot[1] = (uint8_t)(addr & 7u);
        else if (addr >= 0x1FF0u && addr <= 0x1FF7u) map->slot[2] = (uint8_t)(addr & 7u);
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
    default:
        break;
    }
}

/* One access, byte and side effects. Every classic mapper switches on a read, so `commit`
 * keeps a debugger peek from moving the bank: MAME passes !side_effects_disabled(). */
static inline int vcsmap_serve(vcsmap_t *map, uint16_t addr, uint8_t data, bool commit)
{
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

    (void)vcsmap_serve(m, a, data, commit);   /* the hotspots, identically */

    if (!(a & 0x1000u) || !commit)
        return;
    store = vcsmap_wport(m, a);
    if (store)
        m->ram[store - 1u] = data;
}

/* Does one of `count` signatures, `siglen` bytes each, occur in the image? MAME's scans stop
 * one short of the last place a signature could start; so does this. */
static inline bool vcsmap_has_signature(const uint8_t *rom, uint32_t len, const uint8_t *sigs,
                                        unsigned count, unsigned siglen)
{
    uint32_t pos;
    unsigned sig;

    for (pos = 0; pos + siglen < len; pos++)
        for (sig = 0; sig < count; sig++)
            if (memcmp(rom + pos, sigs + sig * siglen, siglen) == 0)
                return true;
    return false;
}

/* The board, as MAME's identify_cart_type() decides it for the schemes here: FE, E0, CV and
 * UA by the code they carry, in MAME's order, then the size. A .cfg sibling overrides it. */
static inline vcsmap_kind_t vcsmap_detect(const uint8_t *rom, uint32_t len)
{
    static const uint8_t sig_fe[][5] = {
        { 0x20, 0x00, 0xD0, 0xC6, 0xC5 }, { 0x20, 0xC3, 0xF8, 0xA5, 0x82 },
        { 0xD0, 0xFB, 0x20, 0x73, 0xFE }, { 0x20, 0x00, 0xF0, 0x84, 0xD6 },
    };
    static const uint8_t sig_e0[][3] = {
        { 0x8D, 0xE0, 0x1F }, { 0x8D, 0xE0, 0x5F }, { 0x8D, 0xE9, 0xFF },
        { 0xAD, 0xE9, 0xFF }, { 0xAD, 0xED, 0xFF }, { 0xAD, 0xF3, 0xBF },
    };
    static const uint8_t sig_cv[][3] = { { 0x9D, 0xFF, 0xF3 }, { 0x99, 0x00, 0xF4 } };
    static const uint8_t sig_ua[][3] = { { 0x8D, 0x40, 0x02 } };

    if (rom && len == 8192) {
        if (vcsmap_has_signature(rom, len, sig_fe[0], 4, 5))
            return VCSMAP_FE;
        if (vcsmap_has_signature(rom, len, sig_e0[0], 6, 3))
            return VCSMAP_E0;
        if (vcsmap_has_signature(rom, len, sig_ua[0], 1, 3))
            return VCSMAP_UA;
    }
    if (rom && (len == 2048 || len == 4096) && vcsmap_has_signature(rom, len, sig_cv[0], 2, 3))
        return VCSMAP_CV;

    switch (len) {
    case 2048:  return VCSMAP_FLAT;
    case 4096:  return VCSMAP_FLAT;
    case 8192:  return VCSMAP_F8;
    case 12288: return VCSMAP_FA;
    case 16384: return VCSMAP_F6;
    case 32768: return VCSMAP_F4;
    default:    return VCSMAP_FLAT;
    }
}

/* Is a Super Chip fitted? Decided as MAME's detect_super_chip() does: two 16K games carry a
 * known signature; otherwise every 4K bank starts with the same 256 bytes, the RAM window the
 * ROM cannot use, and the reset vector points past it. */
static inline bool vcsmap_has_superchip(const uint8_t *rom, uint32_t len)
{
    static const uint8_t signature[][5] = {
        { 0xA2, 0x7F, 0x9D, 0x00, 0xF0 },   /* Dig Dug      */
        { 0xAE, 0xF6, 0xFF, 0x4C, 0x00 },   /* Off the Wall */
    };
    uint32_t pos;

    if (!rom || (len != 8192 && len != 16384 && len != 32768))
        return false;
    if (len == 16384 && vcsmap_has_signature(rom, len, signature[0], 2, 5))
        return true;
    for (pos = 0x1000; pos < len; pos += 0x1000)
        if (memcmp(rom, rom + pos, 0x100) != 0)
            return false;
    return ((((uint32_t)rom[0x0FFD] << 8) | rom[0x0FFC]) & 0x0FFFu) >= 0x0100u;
}

/* The scheme a pushed image's .cfg sibling names. Leading blanks, any case, and anything
 * after the name are accepted; an unknown name falls back to size detection rather than
 * refusing to boot. */
static inline vcsmap_kind_t vcsmap_from_name(const char *s, unsigned len)
{
    static const struct { const char *n; unsigned l; vcsmap_kind_t k; } tab[] = {
        { "FLAT", 4, VCSMAP_FLAT }, { "2K", 2, VCSMAP_FLAT },
        { "4K", 2, VCSMAP_FLAT },
        { "F8SC", 4, VCSMAP_F8 },   { "F8", 2, VCSMAP_F8 },
        { "F6SC", 4, VCSMAP_F6 },   { "F6", 2, VCSMAP_F6 },
        { "F4SC", 4, VCSMAP_F4 },   { "F4", 2, VCSMAP_F4 },
        { "FA", 2, VCSMAP_FA },     { "E0", 2, VCSMAP_E0 },
        { "UA", 2, VCSMAP_UA },     { "FE", 2, VCSMAP_FE },
        { "CV", 2, VCSMAP_CV },
    };
    unsigned i, j, start = 0;

    while (start < len && (s[start] == ' ' || s[start] == '\t'
                           || s[start] == '\r' || s[start] == '\n'))
        start++;

    /* Longest names first, so "F8SC" is not eaten by "F8". */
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
    return VCSMAP_NONE;         /* caller falls back to size detection */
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
    default:          return "none";
    }
}

#endif /* VCSMAP_H */
