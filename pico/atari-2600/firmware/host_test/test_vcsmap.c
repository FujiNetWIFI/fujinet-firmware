/* test_vcsmap.c -- vcsmap.h against a reference transcribed from MAME's
 * src/devices/bus/vcs/rom.cpp, and its Super Chip detection from vcs_slot.cpp, kept in MAME's
 * shape so it can disagree with vcsmap.h. Its taps run after the read, as MAME's do
 * (emumem_het.cpp). That code carries this notice:
 *
 * Copyright (c) Fabio Priuli, Cowering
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
    uint8_t ram[1024];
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
        case VCSMAP_F8: case VCSMAP_F6: case VCSMAP_F4: case VCSMAP_FA:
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
        default:
            break;
        }
    }

    if (!commit)
        return data;

    /* ---- the taps, which run after the read ---- */
    switch (k) {
    case VCSMAP_F8:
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
    case VCSMAP_CV: if (a >= 0x1400 && a <= 0x17FF) r->ram[a - 0x1400] = d; break;
    case VCSMAP_FA: if (a <= 0x10FF)                r->ram[a - 0x1000] = d; break;
    case VCSMAP_F8: case VCSMAP_F6: case VCSMAP_F4:
        if (r->superchip && a <= 0x107F)            r->ram[a - 0x1000] = d;
        break;
    default: break;
    }
}

/* vcs_cart_slot_device::detect_super_chip(), off-by-one and all. */
static int ref_detect_super_chip(const uint8_t *cart, uint32_t len)
{
    static const unsigned char signatures[][5] = {
        { 0xa2, 0x7f, 0x9d, 0x00, 0xf0 }, // dig dug
        { 0xae, 0xf6, 0xff, 0x4c, 0x00 }  // off the wall
    };

    if (len == 0x4000)
    {
        for (int pos = 0; pos < (int)(len - sizeof signatures[0]); pos++)
        {
            for (int sig = 0; sig < 2; sig++)
            {
                if (!memcmp(&cart[pos], &signatures[sig], sizeof signatures[0]))
                {
                    return 1;
                }
            }
        }
    }
    for (int bank = 0x1000; bank < (int)len; bank += 0x1000)
    {
        if (memcmp(cart, cart + bank, 0x100))
        {
            return 0;
        }
    }
    if ((((cart[0x0ffd] << 8) | cart[0x0ffc]) & 0x0fff) < 0x0100)
    {
        return 0;
    }
    return 1;
}

/* detect_modeFE(), detect_modeE0(), detect_modeCV() and detect_modeUA(): one scan, as each
 * of MAME's is the same loop over its own table. */
static int ref_scan(const uint8_t *cart, uint32_t len, const unsigned char *sigs, int count,
                    int siglen)
{
    int numfound = 0;

    for (int pos = 0; pos < (int)(len - siglen); pos++)
    {
        for (int sig = 0; sig < count && !numfound; sig++)
        {
            if (!memcmp(&cart[pos], sigs + sig * siglen, siglen))
            {
                numfound = 1;
            }
        }
    }
    return numfound;
}

/* identify_cart_type(), for the schemes vcsmap.h serves: the detectors for the others are
 * left out, along with the boards they would pick. */
static vcsmap_kind_t ref_identify(const uint8_t *cart, uint32_t len)
{
    static const unsigned char sig_fe[][5] = {
        { 0x20, 0x00, 0xd0, 0xc6, 0xc5 }, { 0x20, 0xc3, 0xf8, 0xa5, 0x82 },
        { 0xd0, 0xfb, 0x20, 0x73, 0xfe }, { 0x20, 0x00, 0xf0, 0x84, 0xd6 }
    };
    static const unsigned char sig_e0[][3] = {
        { 0x8d, 0xe0, 0x1f }, { 0x8d, 0xe0, 0x5f }, { 0x8d, 0xe9, 0xff },
        { 0xad, 0xe9, 0xff }, { 0xad, 0xed, 0xff }, { 0xad, 0xf3, 0xbf }
    };
    static const unsigned char sig_cv[][3] = { { 0x9d, 0xff, 0xf3 }, { 0x99, 0x00, 0xf4 } };
    static const unsigned char sig_ua[3] = { 0x8d, 0x40, 0x02 };

    if (len == 0x2000 && ref_scan(cart, len, sig_fe[0], 4, 5))
        return VCSMAP_FE;
    if (len == 0x2000 && ref_scan(cart, len, sig_e0[0], 6, 3))
        return VCSMAP_E0;
    if ((len == 0x0800 || len == 0x1000) && ref_scan(cart, len, sig_cv[0], 2, 3))
        return VCSMAP_CV;
    if (len == 0x2000 && ref_scan(cart, len, sig_ua, 1, 3))
        return VCSMAP_UA;
    switch (len)
    {
        case 0x800:
        case 0x1000:
            return VCSMAP_FLAT;
        case 0x2000:
            return VCSMAP_F8;
        case 0x3000:
            return VCSMAP_FA;
        case 0x4000:
            return VCSMAP_F6;
        case 0x8000:
            return VCSMAP_F4;
        default:
            return VCSMAP_FLAT;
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
    default:          return "?";
    }
}

static uint32_t rng = 12345;
static uint32_t next_rand(void)
{
    rng = rng * 1103515245u + 12345u;
    return rng >> 8;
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
        case 1:  a = (uint16_t)(0x01E0u + (x & 0x3Fu)); break;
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
        if (memcmp(m.ram, r.ram, sizeof m.ram) != 0) {
            fprintf(stderr, "FAIL: %s step %u $%04X: cartridge RAM diverged\n",
                    kindname(k), i, a);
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

/* The .cfg sibling: read tolerantly (case, blanks, trailing junk), "F8SC" not taken as
 * "F8", and an unknown name yields NONE so the caller falls back to size. */
static void test_cfg_hint(void)
{
    static const struct { const char *s; vcsmap_kind_t k; bool sc; } cases[] = {
        { "F8\n",            VCSMAP_F8,   false },
        { "f8",              VCSMAP_F8,   false },
        { "  E0\r\n",        VCSMAP_E0,   false },
        { "UA # up to date", VCSMAP_UA,   false },
        { "FE",              VCSMAP_FE,   false },
        { "F8SC\n",          VCSMAP_F8,   true  },
        { "f6sc",            VCSMAP_F6,   true  },
        { "F4SC",            VCSMAP_F4,   true  },
        { "FA",              VCSMAP_FA,   false },
        { "CV\n",            VCSMAP_CV,   false },
        { "4K",              VCSMAP_FLAT, false },
        { "3E",              VCSMAP_NONE, false },   /* not implemented yet */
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
    };
    static uint8_t img[32768];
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

/* Images built to land on both sides of every rule MAME applies, which only the sizes it
 * checks (8K, 16K, 32K) can pass. */
static void test_superchip_detect(void)
{
    static const uint32_t sizes[] = { 4096, 8192, 12288, 16384, 32768 };
    static const uint8_t digdug[5] = { 0xA2, 0x7F, 0x9D, 0x00, 0xF0 };
    static uint8_t rom[32768];
    unsigned iter, yes = 0, sigs = 0;

    for (iter = 0; iter < 20000; iter++) {
        uint32_t len = sizes[next_rand() % (sizeof sizes / sizeof sizes[0])];
        uint32_t pos;

        for (pos = 0; pos < len; pos++)
            rom[pos] = (uint8_t)next_rand();
        if (next_rand() % 2)
            for (pos = 0x1000; pos < len; pos += 0x1000)
                memcpy(rom + pos, rom, 0x100);
        if (next_rand() % 3 == 0)
            rom[0x0FFD] = (uint8_t)((rom[0x0FFD] & 0xF0) | 0x00);   /* into the window */
        if (next_rand() % 4 == 0) {
            /* Anywhere, the last two places MAME could look included. */
            uint32_t spot = len - 5 - (next_rand() % 3);

            if (next_rand() % 2)
                spot = next_rand() % (len - 5);
            memcpy(rom + spot, digdug, sizeof digdug);
            sigs++;
        }

        /* MAME's caller asks only at these sizes. */
        int want = (len == 0x2000 || len == 0x4000 || len == 0x8000)
                   && ref_detect_super_chip(rom, len);
        int got = vcsmap_has_superchip(rom, len);

        if (got != want) {
            fprintf(stderr, "FAIL: Super Chip on a %u-byte image: want %d got %d\n",
                    len, want, got);
            fails++;
            return;
        }
        yes += (unsigned)got;
    }
    if (yes < 1000 || sigs < 1000) {
        fprintf(stderr, "FAIL: the detection test hit too few cases (%u found, %u signatures)\n",
                yes, sigs);
        fails++;
    }
}

/* Images carrying one, two or none of the boards' signatures, anywhere they can start. */
static void test_detect(void)
{
    static const uint8_t plant[][5] = {
        { 0x20, 0x00, 0xD0, 0xC6, 0xC5 }, { 0xD0, 0xFB, 0x20, 0x73, 0xFE },   /* FE */
        { 0x8D, 0xE0, 0x1F, 0, 0 },       { 0xAD, 0xF3, 0xBF, 0, 0 },         /* E0 */
        { 0x9D, 0xFF, 0xF3, 0, 0 },       { 0x99, 0x00, 0xF4, 0, 0 },         /* CV */
        { 0x8D, 0x40, 0x02, 0, 0 },                                            /* UA */
    };
    static const uint32_t sizes[] = { 2048, 4096, 8192, 12288, 16384, 32768 };
    static uint8_t rom[32768];
    unsigned iter, seen[VCSMAP_NKINDS] = { 0 };

    for (iter = 0; iter < 20000; iter++) {
        uint32_t len = sizes[next_rand() % (sizeof sizes / sizeof sizes[0])];
        uint32_t pos;
        unsigned count = next_rand() % 3, idx;

        for (pos = 0; pos < len; pos++)
            rom[pos] = (uint8_t)next_rand();
        for (idx = 0; idx < count; idx++) {
            uint32_t spot = next_rand() % 2 ? next_rand() % (len - 5)
                                            : len - 5 - (next_rand() % 3);

            memcpy(rom + spot, plant[next_rand() % (sizeof plant / sizeof plant[0])], 5);
        }

        vcsmap_kind_t want = ref_identify(rom, len);
        vcsmap_kind_t got = vcsmap_detect(rom, len);

        if (got != want) {
            fprintf(stderr, "FAIL: a %u-byte image detected as %s, MAME says %s\n",
                    len, vcsmap_name(got), vcsmap_name(want));
            fails++;
            return;
        }
        seen[got]++;
    }
    if (seen[VCSMAP_FE] < 100 || seen[VCSMAP_E0] < 100 || seen[VCSMAP_UA] < 100
        || seen[VCSMAP_CV] < 100 || seen[VCSMAP_F8] < 100) {
        fprintf(stderr, "FAIL: the detection test reached too few boards\n");
        fails++;
    }
}

int main(void)
{
    const unsigned N = 200000;

    test_hotspot_ordering();
    test_cfg_hint();
    test_hint_is_spent();
    test_watch_low();
    test_superchip_detect();
    test_detect();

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

    if (fails) {
        printf("test_vcsmap: %d failures\n", fails);
        return 1;
    }
    printf("test_vcsmap: PASS (9 schemes, 13 configurations, %u fuzzed "
           "accesses each, byte and bank state against MAME's handlers, "
           "plus each board's RAM write port, board and Super Chip detection, the .cfg hint, its one-shot lifetime, "
           "and the low-bus watch)\n", N);
    return 0;
}
