/* vcsdpc.h -- the DPC chip on Pitfall II's board, behaving as MAME's dpc.cpp does; test_dpc.c
 * checks it against a transcription. Static inline, like vcsmap.h, so core1, the MAME device
 * and the host tests run one implementation.
 *
 * Every read register's byte waits ready in out[], so core1 answers a DPC read with one load,
 * as it answers ROM. What the read changes, a store, and the music oscillator's ticks are
 * folded back into out[] afterwards, while the console is busy elsewhere: none of it divides.
 */

#ifndef VCSDPC_H
#define VCSDPC_H

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

/* core1 runs these between bus cycles, where a call's overhead is time it does not have. */
#if defined(__GNUC__)
#define VCSDPC_INLINE static inline __attribute__((always_inline))
#define VCSDPC_OUTLINE static __attribute__((noinline, unused))
#else
#define VCSDPC_INLINE static inline
#define VCSDPC_OUTLINE static inline
#endif

/* A DPC image: 8K of program, 2K of display data, and the 255 or 256 bytes MAME's take on. */
#define VCSDPC_IMAGE_MIN 0x2800u
#define VCSDPC_IMAGE_MAX 0x2900u

/* The music oscillator, an RC circuit on the real board. Stella's 20 kHz; MAME uses 18.4. */
#define VCSDPC_OSC_HZ 20000u

typedef struct {
    /* The eight data fetchers. Only 5-7 have a music mode and an oscillator input. */
    uint8_t top[8], bottom[8], low[8], high[8];
    uint8_t flag[8];            /* 0x00 or 0xFF */
    bool music[8], osc[8];

    uint8_t movamt, latch62, latch64;
    uint8_t shift;              /* the random number generator */
    const uint8_t *display;     /* the 2K after the program's 8K */

    /* What core1 leaves for vcsdpc_job(): a parked store, oscillator ticks not started, and
     * the music fetcher a started tick reaches next (0: none). */
    bool pending;
    uint8_t pend_off, pend_data;
    uint8_t ticks, stage;

    uint8_t out[64];            /* what a read of $1000 + n answers */
} vcsdpc_t;

VCSDPC_INLINE uint8_t vcsdpc_next_shift(uint8_t shift)
{
    return (uint8_t)((shift << 1)
                     | (~((shift >> 7) ^ (shift >> 5) ^ (shift >> 4) ^ (shift >> 3)) & 1u));
}

/* Fetcher `idx`'s entries in out[]: its display byte through each read function. */
VCSDPC_INLINE void vcsdpc_refresh(vcsdpc_t *dpc, unsigned idx)
{
    static const uint8_t reversed[16] = {
        0x0, 0x8, 0x4, 0xC, 0x2, 0xA, 0x6, 0xE, 0x1, 0x9, 0x5, 0xD, 0x3, 0xB, 0x7, 0xF,
    };
    uint32_t disp = dpc->display[~((uint32_t)dpc->low[idx] | (uint32_t)dpc->high[idx] << 8)
                                 & 0x7FFu];
    uint32_t mask = dpc->flag[idx];

    dpc->out[0x08 + idx] = (uint8_t)disp;
    dpc->out[0x10 + idx] = (uint8_t)(disp & mask);
    dpc->out[0x18 + idx] = (uint8_t)(((disp << 4) | (disp >> 4)) & mask);
    dpc->out[0x20 + idx] = (uint8_t)(((uint32_t)reversed[disp & 0xFu] << 4
                                      | reversed[disp >> 4]) & mask);
    dpc->out[0x28 + idx] = (uint8_t)((disp >> 1) & mask);
    dpc->out[0x30 + idx] = (uint8_t)((disp << 1) & mask);
    dpc->out[0x38 + idx] = (uint8_t)mask;
}

/* $1004-$1007: the music fetchers' amplitude, with MOVAMT's top nibble on a draw-line carry.
 * $1004/5 move latch 64 into latch 62 first; $1006/7 do not. */
VCSDPC_INLINE void vcsdpc_refresh_sound(vcsdpc_t *dpc)
{
    static const uint8_t amplitude[8] = { 0x00, 0x04, 0x05, 0x09, 0x06, 0x0A, 0x0B, 0x0F };
    uint32_t pick = (uint32_t)(dpc->music[5] && dpc->flag[5])
                    | (uint32_t)(dpc->music[6] && dpc->flag[6]) << 1
                    | (uint32_t)(dpc->music[7] && dpc->flag[7]) << 2;
    uint32_t amp = amplitude[pick], carry = dpc->movamt & 0xF0u;
    uint8_t moved = (uint8_t)((dpc->latch64 + dpc->top[4] > 0xFFu) ? carry | amp : amp);
    uint8_t kept = (uint8_t)((dpc->latch62 + dpc->top[4] > 0xFFu) ? carry | amp : amp);

    dpc->out[4] = dpc->out[5] = moved;
    dpc->out[6] = dpc->out[7] = kept;
}

VCSDPC_INLINE void vcsdpc_refresh_random(vcsdpc_t *dpc)
{
    uint8_t next = vcsdpc_next_shift(dpc->shift);

    dpc->out[0] = dpc->out[1] = dpc->out[2] = dpc->out[3] = next;
}

/* The flag rises when the low counter reaches top and falls at bottom. */
VCSDPC_INLINE void vcsdpc_check_flag(vcsdpc_t *dpc, unsigned idx)
{
    if (dpc->low[idx] == dpc->top[idx])
        dpc->flag[idx] = 0xFFu;
    if (dpc->low[idx] == dpc->bottom[idx])
        dpc->flag[idx] = 0x00u;
}

VCSDPC_INLINE void vcsdpc_decrement(vcsdpc_t *dpc, unsigned idx)
{
    if (dpc->low[idx]-- == 0u) {
        dpc->high[idx]--;
        if (idx > 4u && dpc->music[idx])
            dpc->low[idx] = dpc->top[idx];
    }
    vcsdpc_check_flag(dpc, idx);
}

/* What a read of $1000 + `off` (0-$3F) changes, once out[off] has answered it. */
VCSDPC_INLINE void vcsdpc_read_done(vcsdpc_t *dpc, unsigned off)
{
    unsigned idx = off & 7u;

    if (off < 4u) {
        dpc->shift = vcsdpc_next_shift(dpc->shift);
        vcsdpc_refresh_random(dpc);
    } else if (off < 8u) {
        if (off < 6u)
            dpc->latch62 = dpc->latch64;
        dpc->latch64 = (uint8_t)(dpc->latch62 + dpc->top[4]);
        vcsdpc_refresh_sound(dpc);
    } else if (idx < 5u || !dpc->osc[idx]) {
        vcsdpc_decrement(dpc, idx);
        vcsdpc_refresh(dpc, idx);
        if (idx > 4u)
            vcsdpc_refresh_sound(dpc);
    }
}

/* vcsdpc_read_done() for vcsmap_touch(), kept out of it: core1 serves DPC from its own loop, and
 * every other board's game loop calls vcsmap_touch(). */
VCSDPC_OUTLINE void vcsdpc_read_done_call(vcsdpc_t *dpc, unsigned off)
{
    vcsdpc_read_done(dpc, off);
}

/* A store to $1040 + `off` (0-$3F). */
VCSDPC_INLINE void vcsdpc_write(vcsdpc_t *dpc, unsigned off, uint8_t data)
{
    unsigned idx = off & 7u;

    switch (off & 0x38u) {
    case 0x00:          /* top */
        dpc->top[idx] = data;
        dpc->flag[idx] = 0x00u;
        vcsdpc_check_flag(dpc, idx);
        break;
    case 0x08:          /* bottom */
        dpc->bottom[idx] = data;
        vcsdpc_check_flag(dpc, idx);
        break;
    case 0x10:          /* low counter; a music fetcher reloads from top instead */
        dpc->low[idx] = data;
        if (idx == 4u)
            dpc->latch64 = data;
        if (idx > 4u && dpc->music[idx])
            dpc->low[idx] = dpc->top[idx];
        vcsdpc_check_flag(dpc, idx);
        break;
    case 0x18:          /* high counter, music mode and oscillator input */
        dpc->high[idx] = data;
        dpc->music[idx] = (data & 0x10u) != 0;
        dpc->osc[idx] = (data & 0x20u) != 0;
        if (idx > 4u && dpc->music[idx] && dpc->low[idx] == 0xFFu) {
            dpc->low[idx] = dpc->top[idx];
            vcsdpc_check_flag(dpc, idx);
        }
        break;
    case 0x20:
        dpc->movamt = data;
        break;
    case 0x30:          /* random number generator reset */
        dpc->shift = 0;
        vcsdpc_refresh_random(dpc);
        return;
    default:
        return;
    }
    vcsdpc_refresh(dpc, idx);
    vcsdpc_refresh_sound(dpc);
}

/* An oscillator tick reaching music fetcher `idx` (5-7): it counts down if the tick clocks it. */
VCSDPC_INLINE void vcsdpc_tick_one(vcsdpc_t *dpc, unsigned idx)
{
    if (dpc->osc[idx]) {
        vcsdpc_decrement(dpc, idx);
        vcsdpc_refresh(dpc, idx);
        vcsdpc_refresh_sound(dpc);
    }
}

VCSDPC_INLINE void vcsdpc_tick(vcsdpc_t *dpc)
{
    unsigned idx;

    for (idx = 5; idx < 8; idx++)
        vcsdpc_tick_one(dpc, idx);
}

/* core1's deferred work, one piece per call, as a whole tick takes longer than any access has
 * to spare: a started tick's next fetcher, else a parked store, else a new tick. A tick so
 * reaches its fetchers on three accesses in a row, a few microseconds apart on an oscillator
 * that drifts more than that, and never with a store between them. A store's next three
 * accesses fetch the instruction after it, so it is in before a DPC read can follow. `tick`
 * says the oscillator came round since the last call. */
VCSDPC_INLINE void vcsdpc_job(vcsdpc_t *dpc, bool tick)
{
    if (tick)
        dpc->ticks++;
    if (!dpc->stage) {
        if (dpc->pending) {
            dpc->pending = false;
            vcsdpc_write(dpc, dpc->pend_off, dpc->pend_data);
            return;
        }
        if (!dpc->ticks)
            return;
        dpc->ticks--;
        dpc->stage = 5;
    }
    vcsdpc_tick_one(dpc, dpc->stage);
    dpc->stage = (uint8_t)((dpc->stage == 7u) ? 0u : dpc->stage + 1u);
}

static inline void vcsdpc_reset(vcsdpc_t *dpc, const uint8_t *display)
{
    unsigned idx;

    memset(dpc, 0, sizeof *dpc);
    dpc->display = display;
    for (idx = 0; idx < 8; idx++)
        vcsdpc_refresh(dpc, idx);
    vcsdpc_refresh_sound(dpc);
    vcsdpc_refresh_random(dpc);
}

#endif /* VCSDPC_H */
