/* test_dpc.c -- vcsdpc.h, and the DPC board in vcsmap.h, against a reference transcribed from
 * MAME's src/devices/bus/vcs/dpc.cpp, kept in MAME's shape so it can disagree with them. That
 * code carries this notice:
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
 * The reference: dpc_device, and the F8 board a26_rom_dpc_device puts it on.
 * -------------------------------------------------------------------------- */
typedef struct {
    uint8_t top, bottom, low, high, flag, music_mode, osc_clk;
} df_t;

typedef struct {
    df_t m_df[8];
    uint8_t m_movamt, m_latch_62, m_latch_64, m_dlc, m_shift_reg;
    const uint8_t *m_displaydata;
    const uint8_t *rom;
    int entry;                  /* the F8 bank */
} ref_t;

static void device_reset(ref_t *ref)
{
    for (int idx = 0; idx < 8; idx++) {
        ref->m_df[idx].osc_clk = 0;
        ref->m_df[idx].flag = 0;
        ref->m_df[idx].music_mode = 0;
    }
}

static void check_flag(ref_t *ref, uint8_t data_fetcher)
{
    /* Set flag when low counter equals top */
    if (ref->m_df[data_fetcher].low == ref->m_df[data_fetcher].top)
        ref->m_df[data_fetcher].flag = 1;

    /* Reset flag when low counter equals bottom */
    if (ref->m_df[data_fetcher].low == ref->m_df[data_fetcher].bottom)
        ref->m_df[data_fetcher].flag = 0;
}

static void decrement_counter(ref_t *ref, uint8_t data_fetcher)
{
    ref->m_df[data_fetcher].low -= 1;
    if (ref->m_df[data_fetcher].low == 0xff)
    {
        ref->m_df[data_fetcher].high -= 1;
        if (data_fetcher > 4 && ref->m_df[data_fetcher].music_mode)
            ref->m_df[data_fetcher].low = ref->m_df[data_fetcher].top;
    }

    check_flag(ref, data_fetcher);
}

/* One fetcher's share of oscillator_tick(), for core1's staged tick. */
static void tick_fetcher(ref_t *ref, int data_fetcher)
{
    if (ref->m_df[data_fetcher].osc_clk)
    {
        decrement_counter(ref, (uint8_t)data_fetcher);
    }
}

static void oscillator_tick(ref_t *ref)
{
    for (int data_fetcher = 5; data_fetcher < 8; data_fetcher++)
    {
        if (ref->m_df[data_fetcher].osc_clk)
        {
            decrement_counter(ref, (uint8_t)data_fetcher);
        }
    }
}

static uint8_t bitswap_nibbles(uint8_t byte) { return (uint8_t)((byte << 4) | (byte >> 4)); }

static uint8_t bitswap_reverse(uint8_t byte)
{
    uint8_t out = 0;
    for (int bit = 0; bit < 8; bit++)
        if (byte & (1 << bit))
            out |= (uint8_t)(0x80 >> bit);
    return out;
}

static uint8_t dpc_read(ref_t *ref, uint32_t offset)
{
    static const uint8_t dpc_amplitude[8] = { 0x00, 0x04, 0x05, 0x09, 0x06, 0x0a, 0x0b, 0x0f };
    uint8_t   data_fetcher = offset & 0x07;
    uint8_t   data = 0xff;

    if (offset < 0x08)
    {
        switch(offset & 0x06)
        {
            case 0x00:      // Random number generator
            case 0x02:
                ref->m_shift_reg = (uint8_t)((ref->m_shift_reg << 1) | (~(((ref->m_shift_reg >> 7) ^ (ref->m_shift_reg >> 5)) ^ ((ref->m_shift_reg >> 4) ^ (ref->m_shift_reg >> 3))) & 1));
                return ref->m_shift_reg;
            case 0x04:      // Sound value, MOVAMT value AND'd with Draw Line Carry; with Draw Line Add
                ref->m_latch_62 = ref->m_latch_64;
                /* fall through */
            case 0x06:      // Sound value, MOVAMT value AND'd with Draw Line Carry; without Draw Line Add
                ref->m_latch_64 = (uint8_t)(ref->m_latch_62 + ref->m_df[4].top);
                ref->m_dlc = (ref->m_latch_62 + ref->m_df[4].top > 0xff) ? 1 : 0;
                data = 0;
                if (ref->m_df[5].music_mode && ref->m_df[5].flag)
                    data |= 0x01;

                if (ref->m_df[6].music_mode && ref->m_df[6].flag)
                    data |= 0x02;

                if (ref->m_df[7].music_mode && ref->m_df[7].flag)
                    data |= 0x04;

                return (uint8_t)((ref->m_dlc ? ref->m_movamt & 0xf0 : 0) | dpc_amplitude[data]);
        }
    }
    else
    {
        uint8_t display_data = ref->m_displaydata[(~((ref->m_df[data_fetcher].low | (ref->m_df[data_fetcher].high << 8))) & 0x7ff)];

        switch (offset & 0x38)
        {
            case 0x08:          // display data
                data = display_data;
                break;
            case 0x10:          // display data AND'd w/flag
                data = ref->m_df[data_fetcher].flag ? display_data : 0x00;
                break;
            case 0x18:          // display data AND'd w/flag, nibbles swapped
                data = ref->m_df[data_fetcher].flag ? bitswap_nibbles(display_data) : 0x00;
                break;
            case 0x20:          // display data AND'd w/flag, byte reversed
                data = ref->m_df[data_fetcher].flag ? bitswap_reverse(display_data) : 0x00;
                break;
            case 0x28:          // display data AND'd w/flag, rotated right
                data = ref->m_df[data_fetcher].flag ? (display_data >> 1) : 0x00;
                break;
            case 0x30:          // display data AND'd w/flag, rotated left
                data = ref->m_df[data_fetcher].flag ? (uint8_t)(display_data << 1) : 0x00;
                break;
            case 0x38:          // flag
                data = ref->m_df[data_fetcher].flag ? 0xff : 0x00;
                break;
        }

        if (data_fetcher < 5 || !ref->m_df[data_fetcher].osc_clk)
        {
            decrement_counter(ref, data_fetcher);
        }
    }
    return data;
}

static void dpc_write(ref_t *ref, uint32_t offset, uint8_t data)
{
    uint8_t data_fetcher = offset & 0x07;

    switch (offset & 0x38)
    {
        case 0x00:          // Top count
            ref->m_df[data_fetcher].top = data;
            ref->m_df[data_fetcher].flag = 0;
            check_flag(ref, data_fetcher);
            break;
        case 0x08:          // Bottom count
            ref->m_df[data_fetcher].bottom = data;
            check_flag(ref, data_fetcher);
            break;
        case 0x10:          // Counter low
            ref->m_df[data_fetcher].low = data;
            if (data_fetcher == 4)
                ref->m_latch_64 = data;

            if (data_fetcher > 4 && ref->m_df[data_fetcher].music_mode)
                ref->m_df[data_fetcher].low = ref->m_df[data_fetcher].top;

            check_flag(ref, data_fetcher);
            break;
        case 0x18:          // Counter high
            ref->m_df[data_fetcher].high = data;
            ref->m_df[data_fetcher].music_mode = data & 0x10;
            ref->m_df[data_fetcher].osc_clk = data & 0x20;
            if (data_fetcher > 4 && ref->m_df[data_fetcher].music_mode && ref->m_df[data_fetcher].low == 0xff)
            {
                ref->m_df[data_fetcher].low = ref->m_df[data_fetcher].top;
                check_flag(ref, data_fetcher);
            }
            break;
        case 0x20:          // Draw line movement value / MOVAMT
            ref->m_movamt = data;
            break;
        case 0x28:          // Not used
            break;
        case 0x30:          // Random number generator reset
            ref->m_shift_reg = 0;
            break;
        case 0x38:          // Not used
            break;
    }
}

/* The board: a26_rom_f8_device's handlers on $1000-$1FFF, then dpc_device's read handler on
 * $1000-$103F and write handler on $1040-$107F over them. */
static uint8_t board_read(ref_t *ref, uint16_t addr)
{
    uint8_t data;

    if (addr >= 0x1000 && addr <= 0x103F)
        return dpc_read(ref, addr - 0x1000);
    data = ref->rom[ref->entry * 0x1000 + (addr & 0xFFF)];
    if (addr == 0x1FF8 || addr == 0x1FF9)
        ref->entry = addr - 0x1FF8;
    return data;
}

static void board_write(ref_t *ref, uint16_t addr, uint8_t data)
{
    if (addr >= 0x1040 && addr <= 0x107F)
        dpc_write(ref, addr - 0x1040, data);
    else if (addr == 0x1FF8 || addr == 0x1FF9)
        ref->entry = addr - 0x1FF8;
}

/* -------------------------------------------------------------------------- */

static uint32_t seed = 4242;
static uint32_t next_rand(void)
{
    seed = seed * 1103515245u + 12345u;
    return seed >> 8;
}

static uint8_t image[VCSDPC_IMAGE_MAX];

static void make_image(void)
{
    uint32_t pos;

    for (pos = 0; pos < sizeof image; pos++)
        image[pos] = (uint8_t)next_rand();
}

static void ref_init(ref_t *ref)
{
    memset(ref, 0, sizeof *ref);
    ref->rom = image;
    ref->m_displaydata = image + 0x2000;
    device_reset(ref);
}

/* Every register of the two models agrees. */
static int same(const vcsdpc_t *dpc, const ref_t *ref)
{
    for (int idx = 0; idx < 8; idx++) {
        const df_t *fetcher = &ref->m_df[idx];

        if (dpc->top[idx] != fetcher->top || dpc->bottom[idx] != fetcher->bottom
            || dpc->low[idx] != fetcher->low || dpc->high[idx] != fetcher->high
            || (dpc->flag[idx] != 0) != (fetcher->flag != 0)
            || dpc->music[idx] != (fetcher->music_mode != 0) || dpc->osc[idx] != (fetcher->osc_clk != 0))
            return 0;
    }
    return dpc->movamt == ref->m_movamt && dpc->latch62 == ref->m_latch_62
        && dpc->latch64 == ref->m_latch_64 && dpc->shift == ref->m_shift_reg;
}

/* An offset that reaches the music fetchers and the random and sound registers often. */
static uint32_t pick_offset(void)
{
    uint32_t roll = next_rand();

    switch (roll & 3u) {
    case 0:  return (roll >> 4) & 7u;                          /* random, sound */
    case 1:  return ((roll >> 4) & 0x38u) | (5u + (roll >> 10) % 3u);   /* fetchers 5-7 */
    default: return (roll >> 4) & 0x3Fu;
    }
}

/* A store's byte: a music fetcher's high counter with its mode bits, often, and low counters
 * at $FF, where the music reload happens. */
static uint8_t pick_data(uint32_t off)
{
    uint32_t roll = next_rand();

    if ((off & 0x38u) == 0x18u && (roll & 1u))
        return (uint8_t)(0x30u | ((roll >> 4) & 7u));
    if ((roll & 7u) == 0u)
        return 0xFFu;
    if ((roll & 7u) == 1u)
        return (uint8_t)((roll >> 8) & 7u);     /* small tops, so the counters wrap */
    return (uint8_t)(roll >> 8);
}

/* vcsdpc.h's registers, one access at a time, as MAME's device takes them. */
static void test_registers(unsigned steps)
{
    vcsdpc_t dpc;
    ref_t ref;
    unsigned step;

    make_image();
    ref_init(&ref);
    vcsdpc_reset(&dpc, image + 0x2000);

    for (step = 0; step < steps; step++) {
        uint32_t roll = next_rand() % 10u;
        uint32_t off = pick_offset();

        if (roll < 5u) {
            uint8_t got = dpc.out[off], want = dpc_read(&ref, off);

            vcsdpc_read_done(&dpc, off);
            if (got != want) {
                fprintf(stderr, "FAIL: step %u: a read of $%04X gave $%02X, MAME $%02X\n",
                        step, 0x1000 + off, got, want);
                fails++;
                return;
            }
        } else if (roll < 8u) {
            uint8_t data = pick_data(off);

            vcsdpc_write(&dpc, off, data);
            dpc_write(&ref, off, data);
        } else {
            vcsdpc_tick(&dpc);
            oscillator_tick(&ref);
        }
        if (!same(&dpc, &ref)) {
            fprintf(stderr, "FAIL: step %u ($%04X): the DPC's registers diverged from MAME's\n",
                    step, 0x1000 + off);
            fails++;
            return;
        }
    }
}

/* core1's order, an access at a time: a DPC read answered from out[], a store parked, and
 * vcsdpc_job() on the other accesses, with the oscillator coming round every 40-80 of them as
 * it does at 20 kHz, and the three accesses after a store fetching the next instruction. MAME
 * takes the store and each fetcher's share of a tick when the cart runs them, and no DPC read
 * may find a store still parked. */
static void test_jobs(unsigned steps)
{
    vcsdpc_t dpc;
    ref_t ref;
    unsigned step, since_store = 4, until_tick = 60, arrived = 0, applied = 0;
    bool tick = false;

    make_image();
    ref_init(&ref);
    vcsdpc_reset(&dpc, image + 0x2000);

    for (step = 0; step < steps; step++) {
        uint32_t roll = next_rand() % 10u;
        uint32_t off = pick_offset();

        if (--until_tick == 0) {
            until_tick = 40 + next_rand() % 41u;
            tick = true;
            arrived++;
        }
        if (roll < 3u && since_store >= 4) {
            /* A store, never sooner than the fourth access after the last one. */
            uint8_t data = pick_data(off);

            dpc.pend_off = (uint8_t)off;
            dpc.pend_data = data;
            dpc.pending = true;
            since_store = 0;
            continue;
        }
        since_store++;
        if (roll < 6u && since_store >= 4) {
            if (dpc.pending) {
                fprintf(stderr, "FAIL: step %u: a DPC read came while a store was parked\n",
                        step);
                fails++;
                return;
            }
            uint8_t got = dpc.out[off], want = dpc_read(&ref, off);

            vcsdpc_read_done(&dpc, off);
            if (got != want) {
                fprintf(stderr, "FAIL: step %u: a read of $%04X gave $%02X, MAME $%02X\n",
                        step, 0x1000 + off, got, want);
                fails++;
                return;
            }
            continue;
        }
        unsigned reach = dpc.stage;
        bool stores = !reach && dpc.pending;

        if (stores)
            dpc_write(&ref, dpc.pend_off, dpc.pend_data);
        else if (!reach && (dpc.ticks || tick))
            reach = 5;                  /* a tick starts */
        vcsdpc_job(&dpc, tick);
        tick = false;
        if (reach) {
            tick_fetcher(&ref, (int)reach);
            if (reach == 7)
                applied++;
        }
        if (!same(&dpc, &ref)) {
            fprintf(stderr, "FAIL: step %u: core1's jobs left the DPC away from MAME's\n", step);
            fails++;
            return;
        }
    }
    if (applied + dpc.ticks + (dpc.stage ? 1u : 0u) != arrived || arrived < steps / 100u) {
        fprintf(stderr, "FAIL: %u ticks arrived, %u ran, %u wait\n", arrived, applied, dpc.ticks);
        fails++;
    }
}

/* The board through vcsmap, as the MAME device and test_vcsmap drive the others. */
static void test_board(unsigned steps)
{
    vcsmap_t map;
    ref_t ref;
    unsigned step;

    make_image();
    ref_init(&ref);
    vcsmap_init(&map, VCSMAP_DPC, image, sizeof image - 1u, false);

    for (step = 0; step < steps; step++) {
        uint32_t roll = next_rand();
        uint16_t addr;

        switch ((roll >> 20) & 3u) {
        case 0:  addr = (uint16_t)(0x1000u + pick_offset()); break;
        case 1:  addr = (uint16_t)(0x1040u + pick_offset()); break;
        case 2:  addr = (uint16_t)(0x1FF0u + (roll & 0xFu)); break;
        default: addr = (uint16_t)(0x1000u | (roll & 0x0FFFu)); break;
        }
        if ((roll & 0xFu) < 2u) {
            vcsdpc_tick(&map.dpc);
            oscillator_tick(&ref);
        } else if ((roll & 0xFu) < 6u) {
            uint8_t data = pick_data(addr & 0x3Fu);

            vcsmap_write(&map, addr, data, true);
            board_write(&ref, addr, data);
        } else {
            int got = vcsmap_serve(&map, addr, 0xFF, true);
            int want = board_read(&ref, addr);

            if (got != want) {
                fprintf(stderr, "FAIL: step %u: the board read $%04X as %d, MAME %d\n",
                        step, addr, got, want);
                fails++;
                return;
            }
        }
        if ((int)map.bank != ref.entry || !same(&map.dpc, &ref)) {
            fprintf(stderr, "FAIL: step %u ($%04X): the board diverged from MAME's\n",
                    step, addr);
            fails++;
            return;
        }
    }
}

/* Sizes: MAME's two, and the 10K to 10K + 256 the ESP32 sends; a .cfg cannot put DPC on less.
 * Around them, only whole 2K blocks and whole Supercharger loads open. */
static void test_sizes(void)
{
    static uint8_t img[0x4000];
    static vcs_mem_t mem;
    uint32_t len;

    for (len = 0x2000; len <= 0x3000; len++) {
        bool dpc = len >= 0x2800 && len <= 0x2900;
        bool open_ok = vcs_gate(len) == 0;

        if (dpc != (vcsmap_detect(img, len) == VCSMAP_DPC)
            || (dpc && !open_ok)
            || (!dpc && open_ok != (len % 0x800 == 0 || len % VCSAR_LOAD_SIZE == 0))) {
            fprintf(stderr, "FAIL: a %u-byte image: detected %s, gate %d\n",
                    len, vcsmap_name(vcsmap_detect(img, len)), vcs_gate(len));
            fails++;
            return;
        }
    }
    vcs_set_cfg(&mem, "DPC", 3);
    if (vcs_gate_image(&mem, img, 0x2000) == 0) {
        fprintf(stderr, "FAIL: a .cfg put DPC on an 8K image, which has no display data\n");
        fails++;
    }
    vcs_set_cfg(&mem, "DPC", 3);
    if (vcs_gate_image(&mem, img, 0x28FF) != 0) {
        fprintf(stderr, "FAIL: a .cfg naming DPC refused Pitfall II's own size\n");
        fails++;
    }
}

int main(void)
{
    const unsigned steps = 400000;

    test_registers(steps);
    test_jobs(steps);
    test_board(steps);
    test_sizes();

    if (fails) {
        printf("test_dpc: %d failures\n", fails);
        return 1;
    }
    printf("test_dpc: PASS (the DPC's registers, core1's parked stores and deferred ticks, and "
           "the board, %u accesses each against MAME's dpc.cpp, plus its sizes)\n", steps);
    return 0;
}
