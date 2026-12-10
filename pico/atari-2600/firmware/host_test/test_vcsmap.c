/* test_vcsmap.c -- vcsmap.h against a reference transcribed from MAME's
 * src/devices/bus/vcs/rom.cpp, kept in MAME's shape so it can disagree with vcsmap.h. Its
 * taps run after the read, as MAME's do (emumem_het.cpp). That code carries this notice:
 *
 * Copyright (c) Fabio Priuli
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are
 * met:
 *
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 *
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 *
 * 3. Neither the name of the copyright holder nor the names of its
 *    contributors may be used to endorse or promote products derived from
 *    this software without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS
 * IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED
 * TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A
 * PARTICULAR PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL THE COPYRIGHT
 * HOLDER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
 * SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED
 * TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF
 * LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING
 * NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
 * SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "vcsmap.h"
#include "vcs_cart.h"

static int fails;

/* --------------------------------------------------------------------------
 * The reference. One struct, one read, one write, per MAME's device.
 * -------------------------------------------------------------------------- */
typedef struct {
    const uint8_t *rom;
    uint32_t rom_size;
    int entry;                  /* m_bank->set_entry() */
    int e0[3];                  /* m_bank[0..2] */
    int superchip;
    uint8_t ram[2048];
    int fe_trigger;             /* m_trigger_on_next_access */
    int fe_ignore;              /* m_ignore_first_read */
} ref_t;

/* install_rom(start, end, mirror, base): MAME folds the mirror bits out of
 * the address before indexing. */
static uint8_t rom_at(const ref_t *r, uint32_t off)
{
    return r->rom[off % r->rom_size];
}

static int ref_read(ref_t *r, vcsmap_kind_t k, uint16_t a, uint8_t bus, int commit)
{
    int data = -1;

    if (a & 0x1000) {
        switch (k) {
        case VCSMAP_FLAT:
            /* 2K: install_rom(0x1000,0x17ff, 0x800, base). 4K: 0x1000-0x1fff. */
            data = rom_at(r, r->rom_size < 0x1000 ? (a & 0x7FF) : (a & 0xFFF));
            break;
        case VCSMAP_CV:
            /* install_rom(0x1000,0x17ff,0x800,base), then
             * install_read_handler(0x1000,0x13ff, read_ram). */
            if (a >= 0x1000 && a <= 0x13FF) data = r->ram[a - 0x1000];
            else                            data = rom_at(r, a & 0x7FF);
            break;
        case VCSMAP_F8: case VCSMAP_F8SW: case VCSMAP_F6: case VCSMAP_F4: case VCSMAP_FA:
            if (k == VCSMAP_FA && a >= 0x1100 && a <= 0x11FF)
                data = r->ram[a - 0x1100];      /* install_read_handler(0x1100,0x11ff) */
            else if (k != VCSMAP_FA && r->superchip && a >= 0x1080 && a <= 0x10FF)
                data = r->ram[a - 0x1080];      /* install_super_chip_handlers */
            else
                data = rom_at(r, (uint32_t)r->entry * 0x1000 + (a & 0xFFF));
            break;
        case VCSMAP_E0:
            if (a <= 0x13FF)      data = rom_at(r, (uint32_t)r->e0[0] * 0x400 + (a & 0x3FF));
            else if (a <= 0x17FF) data = rom_at(r, (uint32_t)r->e0[1] * 0x400 + (a & 0x3FF));
            else if (a <= 0x1BFF) data = rom_at(r, (uint32_t)r->e0[2] * 0x400 + (a & 0x3FF));
            else                  data = rom_at(r, 7u * 0x400 + (a & 0x3FF));
            break;
        case VCSMAP_UA: case VCSMAP_FE:
            data = rom_at(r, (uint32_t)r->entry * 0x1000 + (a & 0xFFF));
            break;
        case VCSMAP_E7:
            /* view[1] (entry 7) reads lo RAM (ram + 0x400) at 0x1400-0x17ff; hi RAM bank n
             * (ram + n * 0x100) reads at 0x1900-0x19ff; install_rom(0x1800,0x1fff, bank 7). */
            if (a >= 0x1900 && a <= 0x19FF)      data = r->ram[r->e0[0] * 0x100 + (a & 0xFF)];
            else if (a >= 0x1800)                data = rom_at(r, 7u * 0x800 + (a & 0x7FF));
            else if (r->entry == 7 && a >= 0x1400) data = r->ram[0x400 + (a & 0x3FF)];
            else                                 data = rom_at(r, (uint32_t)r->entry * 0x800 + (a & 0x7FF));
            break;
        case VCSMAP_F0:
            /* install_read_bank(0x1000,0x1fff); read_current_bank() at 0x1fec */
            if (a == 0x1FEC) data = r->entry;
            else             data = rom_at(r, (uint32_t)r->entry * 0x1000 + (a & 0xFFF));
            break;
        case VCSMAP_3F:
            /* install_read_bank(0x1000,0x17ff); install_rom(0x1800,0x1fff, last bank). */
            if (a < 0x1800) data = rom_at(r, (uint32_t)r->entry * 0x800 + (a & 0x7FF));
            else            data = rom_at(r, r->rom_size - 0x800 + (a & 0x7FF));
            break;
        default:
            break;
        }
    }

    if (!commit)
        return data;

    /* ---- the taps, which run after the read ---- */
    switch (k) {
    case VCSMAP_F8: case VCSMAP_F8SW:
        if (a >= 0x1FF8 && a <= 0x1FF9) r->entry = a - 0x1FF8;
        break;
    case VCSMAP_F6:
        if (a >= 0x1FF6 && a <= 0x1FF9) r->entry = a - 0x1FF6;
        break;
    case VCSMAP_F4:
        if (a >= 0x1FF4 && a <= 0x1FFB) r->entry = a - 0x1FF4;
        break;
    case VCSMAP_FA:
        if (a >= 0x1FF8 && a <= 0x1FFA) r->entry = a - 0x1FF8;
        break;
    case VCSMAP_E0:
        if (a >= 0x1FE0 && a <= 0x1FE7)      r->e0[0] = a & 7;
        else if (a >= 0x1FE8 && a <= 0x1FEF) r->e0[1] = a & 7;
        else if (a >= 0x1FF0 && a <= 0x1FF7) r->e0[2] = a & 7;
        break;
    case VCSMAP_UA:
        /* install_readwrite_tap(0x200, 0x27f): change_bank(offset) with
         * set_entry((offset >> 6) & 1). `offset` here is the raw address. */
        if (a >= 0x200 && a <= 0x27F) r->entry = (a >> 6) & 1;
        break;
    case VCSMAP_FE:
        /* switch_bank(data) on a read at 0x1ff or anywhere in 0x1000-0x1fff;
         * trigger_bank() on an access to 0x1fe. */
        if ((a == 0x1FF || (a & 0x1000)) && r->fe_trigger) {
            uint8_t d = (data >= 0) ? (uint8_t)data : bus;
            r->entry = (d & 0x20) ? 0 : 1;
            r->fe_trigger = 0;
        }
        if (a == 0x1FE) {
            if (r->fe_ignore) r->fe_ignore = 0;
            else              r->fe_trigger = 1;
        }
        break;
    case VCSMAP_E7:
        /* read taps 0x1fe0-0x1fe7 switch_rom_bank(), 0x1fe8-0x1feb switch_ram_bank() */
        if (a >= 0x1FE0 && a <= 0x1FE7)      r->entry = a - 0x1FE0;
        else if (a >= 0x1FE8 && a <= 0x1FEB) r->e0[0] = a - 0x1FE8;
        break;
    case VCSMAP_F0:
        /* install_read_tap / install_write_handler(0x1ff0): switch_bank() */
        if (a == 0x1FF0) r->entry = (r->entry + 1) & 0x0F;
        break;
    case VCSMAP_3F:
        /* install_write_tap(0x00, 0x3f): set_entry(data & m_bank_mask). The cart takes $3F
         * alone and, with no R/W line, a read there too; see vcsmap.h. */
        if (a == 0x3F) r->entry = bus & ((r->rom_size >> 11) - 1);
        break;
    default:
        break;
    }
    return data;
}

static void ref_write(ref_t *r, vcsmap_kind_t k, uint16_t a, uint8_t d, int commit)
{
    /* Every mapper's write handlers sit on the same addresses as its read
     * taps, because real hardware cannot tell the two apart. */
    (void)ref_read(r, k, a, d, commit);
    if (!commit || !(a & 0x1000))
        return;
    switch (k) {
    case VCSMAP_E7:
        /* view[1] write bank 0x1000-0x13ff (lo RAM); write bank 0x1800-0x18ff (hi RAM) */
        if (r->entry == 7 && a <= 0x13FF)     r->ram[0x400 + (a & 0x3FF)] = d;
        else if (a >= 0x1800 && a <= 0x18FF)  r->ram[r->e0[0] * 0x100 + (a & 0xFF)] = d;
        break;
    case VCSMAP_CV: if (a >= 0x1400 && a <= 0x17FF) r->ram[a - 0x1400] = d; break;
    case VCSMAP_FA: if (a <= 0x10FF)                r->ram[a - 0x1000] = d; break;
    case VCSMAP_F8: case VCSMAP_F6: case VCSMAP_F4:
        if (r->superchip && a <= 0x107F)            r->ram[a - 0x1000] = d;
        break;
    default: break;
    }
}

/* -------------------------------------------------------------------------- */

static const char *kindname(vcsmap_kind_t k)
{
    switch (k) {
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
    default:          return "?";
    }
}

static uint32_t rng = 12345;
static uint32_t next_rand(void)
{
    rng = rng * 1103515245u + 12345u;
    return rng >> 8;
}

/* One address, or with `sweep` every address with A12 high, read through the table. */
static int table_matches(const vcsmap_t *map, uint16_t addr, bool sweep)
{
    uint32_t where;

    if (!sweep)
        return vcsmap_read(map, addr) == vcsmap_peek(map, addr);
    for (where = 0x1000; where < 0x2000; where++)
        if (vcsmap_read(map, where) != vcsmap_peek(map, (uint16_t)where))
            return 0;
    return 1;
}

static void run(vcsmap_kind_t k, uint32_t size, int superchip, unsigned steps)
{
    static uint8_t rom[64 * 1024];
    vcsmap_t m;
    ref_t r;
    unsigned i;

    /* Every byte distinct within its bank, so a wrong bank or a wrong slice
     * shows up immediately rather than aliasing onto the right answer. */
    for (i = 0; i < size; i++)
        rom[i] = (uint8_t)(i * 7u + (i >> 8) * 31u + 1u);

    vcsmap_init(&m, k, rom, size, superchip != 0);
    memset(&r, 0, sizeof r);
    r.rom = rom;
    r.rom_size = size;
    r.superchip = superchip;
    /* The cart starts a game from the swap stub's JMP, not a CPU reset, so MAME's reset-time
     * $01FE read has nothing to skip. */
    r.fe_ignore = 0;
    if (k == VCSMAP_3F)
        r.entry = (int)(size >> 11) - 1;     /* device_reset(): the last bank */
    else if (k == VCSMAP_F8SW)
        r.entry = 1;                        /* get_start_bank() */

    /* The write port the cart samples instead of driving is exactly where MAME's board
     * stores into its RAM. */
    for (i = 0x1000; i < 0x2000; i++) {
        ref_t probe = r;

        ref_write(&probe, k, (uint16_t)i, 0xA5, 1);
        if ((memcmp(probe.ram, r.ram, sizeof r.ram) != 0) != (vcsmap_wport(&m, i) != 0)) {
            fprintf(stderr, "FAIL: %s size %u sc=%d: $%04X write port %d, MAME stores %d\n",
                    kindname(k), size, superchip, i, vcsmap_wport(&m, i) != 0,
                    memcmp(probe.ram, r.ram, sizeof r.ram) != 0);
            fails++;
            return;
        }
        if (vcsmap_wport(&m, i)) {
            /* The bus loop's one-byte store leaves what MAME's whole write handler does. */
            vcsmap_t direct = m;

            direct.ram[vcsmap_wport(&direct, i) - 1] = 0xA5;
            if (memcmp(direct.ram, probe.ram, sizeof probe.ram) != 0
                || (int)direct.bank != probe.entry || direct.slot[0] != probe.e0[0]
                || direct.slot[1] != probe.e0[1] || direct.slot[2] != probe.e0[2]) {
                fprintf(stderr, "FAIL: %s size %u sc=%d: a store to $%04X differs from "
                                "MAME's\n", kindname(k), size, superchip, i);
                fails++;
                return;
            }
        }
    }

    for (i = 0; i < steps; i++) {
        uint32_t x = next_rand();
        uint8_t bus = (uint8_t)next_rand();
        uint16_t a;
        int is_write = (x & 0x30000u) == 0;      /* a minority of accesses */

        /* Bias toward the hotspot pages, which uniform addresses would rarely hit. */
        switch ((x >> 20) & 3u) {
        case 0:  a = (uint16_t)(0x1FE0u + (x & 0x1Fu)); break;
        case 1:  a = (uint16_t)(((x & 0x40000u) ? 0x0020u : 0x01E0u) + (x & 0x3Fu)); break;
        case 2:  a = (uint16_t)(0x1000u + (x & 0x1FFu)); break;
        default: a = (uint16_t)(x & 0x1FFFu); break;
        }

        int got, want;
        if (is_write) {
            vcsmap_write(&m, a, bus, true);
            ref_write(&r, k, a, bus, 1);
            got = want = 0;
        } else {
            /* As core1 calls it: below A12 the bus is read only where the board needs it. */
            uint8_t seen = ((a & 0x1000) || vcsmap_low_needs_bus(&m, a)) ? bus : 0xFF;

            got  = vcsmap_serve(&m, a, seen, true);
            want = ref_read(&r, k, a, bus, 1);
        }

        if (got != want) {
            fprintf(stderr, "FAIL: %s size %u sc=%d step %u %s $%04X: "
                            "want %d got %d\n",
                    kindname(k), size, superchip, i,
                    is_write ? "write" : "read", a, want, got);
            fails++;
            return;
        }
        if ((int)m.bank != r.entry || m.slot[0] != r.e0[0]
            || m.slot[1] != r.e0[1] || m.slot[2] != r.e0[2]) {
            fprintf(stderr, "FAIL: %s step %u $%04X: bank state diverged "
                            "(bank %u/%d slots %u,%u,%u / %d,%d,%d)\n",
                    kindname(k), i, a, m.bank, r.entry,
                    m.slot[0], m.slot[1], m.slot[2],
                    r.e0[0], r.e0[1], r.e0[2]);
            fails++;
            return;
        }
        if (memcmp(m.ram, r.ram, sizeof r.ram) != 0) {
            fprintf(stderr, "FAIL: %s step %u $%04X: cartridge RAM diverged\n",
                    kindname(k), i, a);
            fails++;
            return;
        }
        /* core1 reads through the live layout, which must answer as vcsmap_peek() does. */
        if (!table_matches(&m, (uint16_t)(0x1000u | (a & 0x0FFFu)), i % 4096u == 0)
            || !table_matches(&m, (uint16_t)(0x1000u | (next_rand() & 0x0FFFu)), false)) {
            fprintf(stderr, "FAIL: %s step %u $%04X: the read table disagrees with "
                            "vcsmap_peek()\n", kindname(k), i, a);
            fails++;
            return;
        }
    }
}

/* A hotspot read returns the old bank's byte, stated outright. */
static void test_hotspot_ordering(void)
{
    static uint8_t rom[8192];
    vcsmap_t m;
    unsigned i;

    for (i = 0; i < sizeof rom; i++)
        rom[i] = (uint8_t)(i >> 12);        /* every byte = its bank number */

    vcsmap_init(&m, VCSMAP_F8, rom, sizeof rom, false);

    if (vcsmap_serve(&m, 0x1FF9, 0, true) != 0) {
        fprintf(stderr, "FAIL: the hotspot read returned the NEW bank; MAME's "
                        "read tap runs after the read, so it must return the "
                        "old one\n");
        fails++;
    }
    if (m.bank != 1) {
        fprintf(stderr, "FAIL: the hotspot did not switch the bank\n");
        fails++;
    }
    if (vcsmap_serve(&m, 0x1000, 0, true) != 1) {
        fprintf(stderr, "FAIL: the switch did not apply to the next access\n");
        fails++;
    }
    /* And with commit off -- a debugger peek -- nothing moves. */
    vcsmap_serve(&m, 0x1FF8, 0, false);
    if (m.bank != 1) {
        fprintf(stderr, "FAIL: a non-committing access moved the bank; the "
                        "MAME debugger would shift it under a running game\n");
        fails++;
    }
}

/* The .cfg sibling: read tolerantly (case, blanks, trailing junk), "F8SC" and "F8SW" not
 * taken as "F8", and an unknown name yields NONE so the caller falls back to size. */
static void test_cfg_hint(void)
{
    static const struct { const char *s; vcsmap_kind_t k; bool sc; } cases[] = {
        { "F8\n",            VCSMAP_F8,   false },
        { "f8",              VCSMAP_F8,   false },
        { "  E0\r\n",        VCSMAP_E0,   false },
        { "UA # up to date", VCSMAP_UA,   false },
        { "FE",              VCSMAP_FE,   false },
        { "F8SC\n",          VCSMAP_F8,   true  },
        { "F8SW\n",          VCSMAP_F8SW, false },
        { "f8sw",            VCSMAP_F8SW, false },
        { "f6sc",            VCSMAP_F6,   true  },
        { "F4SC",            VCSMAP_F4,   true  },
        { "FA",              VCSMAP_FA,   false },
        { "CV\n",            VCSMAP_CV,   false },
        { "4K",              VCSMAP_FLAT, false },
        { "3F",              VCSMAP_3F,   false },
        { "E7",              VCSMAP_E7,   false },
        { "f0\n",            VCSMAP_F0,   false },
        { "DPC",             VCSMAP_DPC,  false },
        { "ar\n",            VCSMAP_AR,   false },
        { "3E",              VCSMAP_NONE, false },   /* a board the cart does not have */
        { "",                VCSMAP_NONE, false },
        { "   ",             VCSMAP_NONE, false },
    };
    unsigned i;

    for (i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        unsigned len = (unsigned)strlen(cases[i].s);
        vcsmap_kind_t k = vcsmap_from_name(cases[i].s, len);
        bool sc = (k != VCSMAP_NONE) && vcsmap_name_is_sc(cases[i].s, len);

        if (k != cases[i].k) {
            fprintf(stderr, "FAIL: .cfg \"%s\" read as %s, want %s\n",
                    cases[i].s, vcsmap_name(k), vcsmap_name(cases[i].k));
            fails++;
        }
        if (sc != cases[i].sc) {
            fprintf(stderr, "FAIL: .cfg \"%s\" superchip %d, want %d\n",
                    cases[i].s, (int)sc, (int)cases[i].sc);
            fails++;
        }
    }
}

/* A hint applies only to the image it came with: MediaTypeROM sends no .cfg when there is
 * none, so a leftover hint would reach the next game. */
static void test_hint_is_spent(void)
{
    static uint8_t e0img[8192], f8img[8192];
    vcs_mem_t m;
    unsigned i;

    for (i = 0; i < sizeof e0img; i++) {
        e0img[i] = (uint8_t)(i * 7 + 1);
        f8img[i] = (uint8_t)(i * 11 + 3);
    }
    memset(&m, 0, sizeof m);

    vcs_set_cfg(&m, "E0\n", 3);
    vcs_set_image(&m, e0img, sizeof e0img);
    if (m.map.kind != VCSMAP_E0) {
        fprintf(stderr, "FAIL: the .cfg hint did not reach the mapper "
                        "(got %s)\n", vcsmap_name(m.map.kind));
        fails++;
    }

    /* Second mount, no sibling. Size detection must decide, not the ghost. */
    vcs_set_image(&m, f8img, sizeof f8img);
    if (m.map.kind != VCSMAP_F8) {
        fprintf(stderr, "FAIL: a stale .cfg hint survived into the next "
                        "image (served %s, want F8)\n",
                vcsmap_name(m.map.kind));
        fails++;
    }
}

/* Only UA and FE, which switch below A12, may be flagged to watch the low bus; any other
 * board would pay for a data sample on every zero-page access. */
static void test_watch_low(void)
{
    static const struct { vcsmap_kind_t k; uint32_t len; bool watch; } cases[] = {
        { VCSMAP_FLAT, 4096,  false }, { VCSMAP_F8, 8192,  false },
        { VCSMAP_F6,  16384,  false }, { VCSMAP_F4, 32768, false },
        { VCSMAP_FA,  12288,  false }, { VCSMAP_E0,  8192, false },
        { VCSMAP_CV,   2048,  false },
        { VCSMAP_UA,   8192,  true  }, { VCSMAP_FE,  8192, true  },
        { VCSMAP_3F,   8192,  true  }, { VCSMAP_F0, 65536, false },
    };
    static uint8_t img[65536];
    vcs_mem_t m;
    unsigned i;

    for (i = 0; i < sizeof img; i++)
        img[i] = (uint8_t)(i * 7 + 1);

    for (i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        vcsmap_t map;

        vcsmap_init(&map, cases[i].k, img, cases[i].len, false);
        if (map.watch_low != cases[i].watch) {
            fprintf(stderr, "FAIL: %s watch_low %d, want %d\n",
                    vcsmap_name(cases[i].k), (int)map.watch_low,
                    (int)cases[i].watch);
            fails++;
        }
    }

    /* And the gate does what it says: a UA game banks from $0240, an F8 game
     * mapped at the same moment does not notice the cycle at all. */
    memset(&m, 0, sizeof m);
    vcs_set_cfg(&m, "UA", 2);
    vcs_set_image(&m, img, 8192);
    vcs_watch(&m, 0x0240, 0x00);
    if (m.map.bank != 1) {
        fprintf(stderr, "FAIL: UA did not bank from $0240 -- the low bus is "
                        "not reaching the mapper\n");
        fails++;
    }
    vcs_watch(&m, 0x0200, 0x00);
    if (m.map.bank != 0) {
        fprintf(stderr, "FAIL: UA did not bank back from $0200\n");
        fails++;
    }

    memset(&m, 0, sizeof m);
    vcs_set_image(&m, img, 8192);           /* no .cfg: an 8K F8 by size */
    vcs_watch(&m, 0x0240, 0x00);
    if (m.map.kind != VCSMAP_F8 || m.map.bank != 0) {
        fprintf(stderr, "FAIL: an F8 game reacted to a $0240 cycle\n");
        fails++;
    }
}

/* E7 at 8K and 12K, which MAME does not map: Stella's CartE7::checkSwitchBank() tables. The
 * last bank doubles as "RAM selected", so its write port and read port appear with it. */
static void test_e7_small(void)
{
    static const struct { uint32_t len; int bank[8]; } sizes[] = {
        { 8192,  { -1, -1, -1, -1, 0, 1, 2, 3 } },       /* only $1FE4-$1FE7 switch */
        { 12288, { 0, 1, 0, 1, 2, 3, 4, 5 } },
    };
    static uint8_t img[12288];
    unsigned idx, pick;

    for (idx = 0; idx < sizeof img; idx++)
        img[idx] = (uint8_t)(idx >> 11);             /* every byte = its 2K bank */

    for (idx = 0; idx < sizeof sizes / sizeof sizes[0]; idx++) {
        vcsmap_t map;
        uint32_t last = sizes[idx].len / 2048 - 1;

        vcsmap_init(&map, VCSMAP_E7, img, sizes[idx].len, false);
        for (pick = 0; pick < 8; pick++) {
            int before = map.bank, want = sizes[idx].bank[pick] < 0 ? before
                                                                    : sizes[idx].bank[pick];

            vcsmap_serve(&map, (uint16_t)(0x1FE0 + pick), 0, true);
            if (map.bank != want || !table_matches(&map, 0, true)
                || vcsmap_serve(&map, 0x1A00, 0, true) != (int)last
                || (vcsmap_wport(&map, 0x1000) != 0) != (map.bank == last)) {
                fprintf(stderr, "FAIL: %u-byte E7: $%04X gave bank %d, want %d\n",
                        sizes[idx].len, 0x1FE0 + pick, map.bank, want);
                fails++;
                break;
            }
        }
    }
}

/* Snow White's own reset vector is in bank 1, where MAME starts it; bank 0's is not its own. */
static void test_snow_white(void)
{
    static uint8_t img[8192];
    vcs_mem_t mem;
    unsigned idx;

    for (idx = 0; idx < sizeof img; idx++)
        img[idx] = (uint8_t)(idx >> 12);    /* every byte = its bank number */
    memset(&mem, 0, sizeof mem);
    vcs_set_cfg(&mem, "F8SW", 4);
    vcs_set_image(&mem, img, sizeof img);
    if (mem.map.kind != VCSMAP_F8SW || vcsmap_read(&mem.map, 0x1FFC) != 1) {
        fprintf(stderr, "FAIL: F8SW served %s from bank %u, want F8SW from bank 1\n",
                vcsmap_name(mem.map.kind), (unsigned)vcsmap_read(&mem.map, 0x1FFC));
        fails++;
    }
}

/* A hybrid's layouts: every bank but the last is the plain board's, and the last serves the
 * mailbox's half from $1800 with its write pages marked for the bus loop and never driven. */
static void test_hybrid(void)
{
    static uint8_t rom[32768], mailbox[FN_BANK_SIZE];
    static const struct { vcsmap_kind_t kind; uint32_t size; uint16_t first_hot; } boards[] = {
        { VCSMAP_F6, 16384, 0x1FF6 }, { VCSMAP_F4, 32768, 0x1FF4 },
    };
    vcsmap_t hyb, plain;
    unsigned idx, bank, superchip;
    uint32_t addr;

    for (idx = 0; idx < sizeof rom; idx++)
        rom[idx] = (uint8_t)(idx * 7u + (idx >> 8) * 31u + 1u);
    for (idx = 0; idx < sizeof mailbox; idx++)
        mailbox[idx] = (uint8_t)(idx * 13u + 5u);

    for (idx = 0; idx < 2; idx++) {
        for (superchip = 0; superchip < 2; superchip++) {
            vcsmap_kind_t kind = boards[idx].kind;
            unsigned last = vcsmap_banks(kind) - 1u;

            vcsmap_prepare(&hyb, rom, boards[idx].size, kind, superchip != 0, mailbox);
            vcsmap_set_kind(&hyb, kind);
            vcsmap_init(&plain, kind, rom, boards[idx].size, superchip != 0);
            for (bank = 0; bank <= last; bank++) {
                (void)vcsmap_serve(&hyb, (uint16_t)(boards[idx].first_hot + bank), 0xFF, true);
                (void)vcsmap_serve(&plain, (uint16_t)(boards[idx].first_hot + bank), 0xFF, true);
                for (addr = 0x1000; addr < 0x2000; addr++) {
                    int pages = addr >= 0x1D00u && addr <= 0x1EFFu;
                    int ours = bank == last && addr >= 0x1800u;
                    int want = !ours ? vcsmap_peek(&plain, (uint16_t)addr)
                                     : pages ? 0xFF : mailbox[addr - 0x1800u];
                    uint32_t port = (ours && pages) ? VCSMAP_WPORT_MAILBOX + (addr & 0x7Fu)
                                                    : vcsmap_wport(&plain, addr);

                    if (vcsmap_peek(&hyb, (uint16_t)addr) != want
                        || vcsmap_read(&hyb, addr) != want || vcsmap_wport(&hyb, addr) != port) {
                        fprintf(stderr, "FAIL: %s hybrid sc=%u bank %u $%04X: read %d/%d "
                                        "port %u, want %d port %u\n",
                                kindname(kind), superchip, bank, (unsigned)addr,
                                vcsmap_peek(&hyb, (uint16_t)addr), vcsmap_read(&hyb, addr),
                                (unsigned)vcsmap_wport(&hyb, addr), want, (unsigned)port);
                        fails++;
                        return;
                    }
                }
            }
        }
    }
}

int main(void)
{
    const unsigned N = 200000;

    test_hotspot_ordering();
    test_cfg_hint();
    test_hint_is_spent();
    test_watch_low();
    test_e7_small();
    test_snow_white();
    test_hybrid();

    run(VCSMAP_FLAT, 2048, 0, N);
    run(VCSMAP_FLAT, 4096, 0, N);
    run(VCSMAP_F8,   8192, 0, N);
    run(VCSMAP_F8,   8192, 1, N);       /* F8SC */
    run(VCSMAP_F6,  16384, 0, N);
    run(VCSMAP_F6,  16384, 1, N);
    run(VCSMAP_F4,  32768, 0, N);
    run(VCSMAP_F4,  32768, 1, N);
    run(VCSMAP_FA,  12288, 0, N);
    run(VCSMAP_E0,   8192, 0, N);
    run(VCSMAP_UA,   8192, 0, N);
    run(VCSMAP_FE,   8192, 0, N);
    run(VCSMAP_CV,   2048, 0, N);
    run(VCSMAP_3F,   8192, 0, N);
    run(VCSMAP_3F,  32768, 0, N);
    run(VCSMAP_3F,  65536, 0, N);
    run(VCSMAP_E7,  16384, 0, N);
    run(VCSMAP_F8SW, 8192, 0, N);
    run(VCSMAP_F0,  65536, 0, N);

    if (fails) {
        printf("test_vcsmap: %d failures\n", fails);
        return 1;
    }
    printf("test_vcsmap: PASS (13 schemes, 19 configurations, %u fuzzed "
           "accesses each, byte and bank state against MAME's handlers, "
           "plus core1's read table, each board's RAM write port, the .cfg hint, its one-shot lifetime, "
           "the low-bus watch, and the F6 and F4 hybrids' layouts)\n", N);
    return 0;
}
