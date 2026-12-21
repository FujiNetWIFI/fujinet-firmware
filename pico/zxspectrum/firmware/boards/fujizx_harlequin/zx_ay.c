/* zx_ay.c -- an AY-3-8910, one sample at a time (zx_ay.h). From the data sheet: each tone
 * counter counts at the clock / 8 and flips its square wave every period (12 bits, 0 as 1), so
 * a channel sounds at clock / (16 x period); noise is a 17-bit shift register (taps 0 and 3)
 * stepped every noise period (5 bits) at the clock / 16; the envelope takes 16 steps a ramp,
 * one every envelope period (16 bits) at the clock / 16, its shape from register 13. A
 * channel is on while (tone or tone off) and (noise or noise off), at its fixed level or the
 * envelope's. The 16 output levels are Matthew Westcott's measurements (comp.sys.sinclair,
 * December 2001) with Russell Marks's adjustment for the AY in a Spectrum, scaled to 0-FFFFh,
 * as FUSE's sound/ay_engine.c has them (GPL-2.0-or-later).
 */

#include <string.h>

#include "zx_ay.h"

#define TICKS_PER_SAMPLE 4u        /* tone ticks per sample: clock / 8 over clock / 32 */
#define LFSR_SEED        1u
#define MIX_DIRECT       22u       /* A or B through 1k ...                     */
#define MIX_SHARED       10u       /* ... C through 2.2k: 22 : 10, out of 32    */
#define MIX_SHIFT        5u

static const uint16_t ay_level[16] = {
    0x0000, 0x0385, 0x053D, 0x0770, 0x0AD7, 0x0FD5, 0x15B0, 0x230C,
    0x2B4C, 0x43C1, 0x5A4B, 0x732F, 0x9204, 0xAFF1, 0xD921, 0xFFFF,
};

static uint16_t tone_period(const zx_ay_t *chip, unsigned chan)
{
    uint16_t period = (uint16_t)(chip->regs[2 * chan] | (chip->regs[2 * chan + 1] << 8));

    return period ? period : 1;
}

static void env_start(zx_ay_t *chip)
{
    chip->env_count = 0;
    chip->env_pos = 0;
    chip->env_hold = false;
    chip->env_flip = (chip->regs[ZX_AY_ENV_SHAPE] & ZX_AY_ATTACK) ? 0 : 15;
}

void zx_ay_reset(zx_ay_t *chip)
{
    memset(chip, 0, sizeof(*chip));
    chip->lfsr = LFSR_SEED;
    chip->env_pos = 15;                /* held silent until register 13 is written */
    chip->env_flip = 15;
    chip->env_hold = true;
}

void zx_ay_write(zx_ay_t *chip, unsigned reg, uint8_t value)
{
    if (reg >= ZX_AY_REGS)
        return;
    chip->regs[reg] = value & zx_ay_mask(reg);
    if (reg == ZX_AY_ENV_SHAPE)        /* a write restarts it, even the same shape */
        env_start(chip);
}

/* After the 16th step: hold at 0 (no CONTINUE), hold at the ramp's end or its opposite
 * (HOLD, ALTERNATE), or ramp again, turned round if ALTERNATE. */
static void env_step(zx_ay_t *chip)
{
    uint8_t shape = chip->regs[ZX_AY_ENV_SHAPE];

    if (chip->env_hold)
        return;
    if (++chip->env_pos < 16)
        return;
    if (!(shape & ZX_AY_CONTINUE)) {
        chip->env_pos = 15;
        chip->env_flip = 15;
        chip->env_hold = true;
    } else if (shape & ZX_AY_HOLD) {
        chip->env_pos = 15;
        if (shape & ZX_AY_ALTERNATE)
            chip->env_flip ^= 15;
        chip->env_hold = true;
    } else {
        chip->env_pos = 0;
        if (shape & ZX_AY_ALTERNATE)
            chip->env_flip ^= 15;
    }
}

static void slow_tick(zx_ay_t *chip)
{
    uint8_t noise_period = chip->regs[ZX_AY_NOISE] ? chip->regs[ZX_AY_NOISE] : 1;
    uint16_t env_period = (uint16_t)(chip->regs[ZX_AY_ENV_FINE]
                                     | (chip->regs[ZX_AY_ENV_COARSE] << 8));

    if (++chip->noise_count >= noise_period) {
        uint32_t bit = (chip->lfsr ^ (chip->lfsr >> 3)) & 1u;

        chip->noise_count = 0;
        chip->lfsr = (chip->lfsr >> 1) | (bit << 16);
    }
    if (++chip->env_count >= (env_period ? env_period : 1u)) {
        chip->env_count = 0;
        env_step(chip);
    }
}

void zx_ay_sample(zx_ay_t *chip, uint32_t level[ZX_AY_CHANNELS])
{
    uint8_t mixer = chip->regs[ZX_AY_MIXER];
    uint32_t sum[ZX_AY_CHANNELS] = {0, 0, 0};

    for (unsigned tick = 0; tick < TICKS_PER_SAMPLE; tick++) {
        uint8_t env_level = (uint8_t)(chip->env_pos ^ chip->env_flip);
        uint8_t noise = (uint8_t)(chip->lfsr & 1u);

        for (unsigned chan = 0; chan < ZX_AY_CHANNELS; chan++) {
            uint8_t amp = chip->regs[ZX_AY_AMP_A + chan];
            unsigned tone_on = ((chip->tone_high >> chan) | (mixer >> chan)) & 1u;
            unsigned noise_on = (noise | (mixer >> (chan + 3))) & 1u;

            if (++chip->tone_count[chan] >= tone_period(chip, chan)) {
                chip->tone_count[chan] = 0;
                chip->tone_high ^= (uint8_t)(1u << chan);
            }
            if (tone_on & noise_on)
                sum[chan] += ay_level[(amp & 0x10) ? env_level : (amp & 0x0F)];
        }
        if (tick & 1u)
            slow_tick(chip);
    }
    for (unsigned chan = 0; chan < ZX_AY_CHANNELS; chan++)
        level[chan] = sum[chan] >> 2;  /* the mean of the four ticks */
}

void zx_ay_mix(const uint32_t level[ZX_AY_CHANNELS], uint16_t top, uint16_t *right,
               uint16_t *left)
{
    uint32_t shared = level[2] * MIX_SHARED;
    uint32_t right_lin = (level[0] * MIX_DIRECT + shared) >> MIX_SHIFT;
    uint32_t left_lin = (level[1] * MIX_DIRECT + shared) >> MIX_SHIFT;

    *right = (uint16_t)((right_lin * top) >> 16);
    *left = (uint16_t)((left_lin * top) >> 16);
}
