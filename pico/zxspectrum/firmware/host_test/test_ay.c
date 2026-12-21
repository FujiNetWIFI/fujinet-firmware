/* test_ay.c -- zx_ay.c, the AY-3-8910 Harlequin-FN plays: reset silence, a tone's period, the
 * mixer, noise, every envelope shape's ramps and holds, and Don Superfo's A + C / B + C mix. */

#include <string.h>

#include "check.h"
#include "zx_ay.h"

#define TOP 1000u

static zx_ay_t chip;

/* Channel A's level for each of count samples. */
static void run(uint32_t *levels, unsigned count)
{
    uint32_t level[ZX_AY_CHANNELS];

    for (unsigned idx = 0; idx < count; idx++) {
        zx_ay_sample(&chip, level);
        levels[idx] = level[0];
    }
}

static void test_reset_is_silent(void)
{
    uint32_t levels[64];

    zx_ay_reset(&chip);
    run(levels, 64);
    for (unsigned idx = 0; idx < 64; idx++)
        CHECK_EQ(levels[idx], 0);
}

/* Period 100: the square flips every 100 ticks at the clock / 8, 25 samples. */
static void test_tone_period(void)
{
    uint32_t levels[200];
    unsigned flips = 0;

    zx_ay_reset(&chip);
    zx_ay_write(&chip, 0, 100);
    zx_ay_write(&chip, ZX_AY_MIXER, 0x3E);   /* tone A only */
    zx_ay_write(&chip, ZX_AY_AMP_A, 15);
    run(levels, 200);
    for (unsigned idx = 1; idx < 200; idx++)
        if ((levels[idx] != 0) != (levels[idx - 1] != 0))
            flips++;
    CHECK_EQ(flips, 7);                       /* 200 / 25 = 8 halves */
    CHECK_EQ(levels[0], 0);                   /* low until the first flip */
    CHECK_EQ(levels[30], ZX_AY_LEVEL_MAX);
}

static void test_mixer_off_is_level(void)
{
    uint32_t levels[8];

    zx_ay_reset(&chip);
    zx_ay_write(&chip, ZX_AY_MIXER, 0x3F);   /* tone and noise off: the level, held */
    zx_ay_write(&chip, ZX_AY_AMP_A, 15);
    run(levels, 8);
    for (unsigned idx = 0; idx < 8; idx++)
        CHECK_EQ(levels[idx], ZX_AY_LEVEL_MAX);
    zx_ay_write(&chip, ZX_AY_AMP_A, 0);
    run(levels, 1);
    CHECK_EQ(levels[0], 0);
}

static void test_noise(void)
{
    uint32_t levels[4000];
    unsigned high = 0;

    zx_ay_reset(&chip);
    zx_ay_write(&chip, ZX_AY_NOISE, 4);
    zx_ay_write(&chip, ZX_AY_MIXER, 0x37);   /* noise A only */
    zx_ay_write(&chip, ZX_AY_AMP_A, 15);
    run(levels, 4000);
    for (unsigned idx = 0; idx < 4000; idx++)
        high += levels[idx] > ZX_AY_LEVEL_MAX / 2;
    CHECK(high > 1600 && high < 2400);        /* about half, and not stuck */
}

/* Envelope period 2: one step a sample. +1 rising, -1 falling, 0 held. */
static void shape(uint8_t value, const int *want, unsigned count)
{
    uint32_t levels[80];

    zx_ay_reset(&chip);
    zx_ay_write(&chip, ZX_AY_MIXER, 0x3F);
    zx_ay_write(&chip, ZX_AY_AMP_A, 0x10);   /* follow the envelope */
    zx_ay_write(&chip, ZX_AY_ENV_FINE, 2);
    zx_ay_write(&chip, ZX_AY_ENV_SHAPE, value);
    run(levels, count + 1);
    for (unsigned idx = 0; idx < count; idx++) {
        int step = levels[idx + 1] > levels[idx] ? 1 : levels[idx + 1] < levels[idx] ? -1 : 0;

        if (step != want[idx]) {
            fprintf(stderr, "shape %X step %u: %d, want %d\n", value, idx, step, want[idx]);
            CHECK(0);
            return;
        }
    }
}

/* 16 levels a ramp: 15 steps inside it, then the turn (or the jump, or the hold). */
static void ramps(int *want, const int *segments, unsigned count)
{
    unsigned pos = 0;

    for (unsigned seg = 0; seg < count; seg++) {
        for (unsigned idx = 0; idx < 15; idx++)
            want[pos++] = segments[2 * seg];
        want[pos++] = segments[2 * seg + 1];
    }
}

static void test_envelope_shapes(void)
{
    int want[64];

    ramps(want, (const int[]){-1, 0, 0, 0}, 2);           /* 0-3, 9: \___ */
    shape(0x00, want, 32);
    shape(0x09, want, 32);
    ramps(want, (const int[]){1, -1, 0, 0}, 2);           /* 4-7, F: /___ */
    shape(0x04, want, 32);
    shape(0x0F, want, 32);
    ramps(want, (const int[]){-1, 1, -1, 1, -1, 1}, 3);   /* 8: \\\\ */
    shape(0x08, want, 48);
    ramps(want, (const int[]){-1, 0, 1, 0, -1, 0}, 3);    /* A: \/\/ */
    shape(0x0A, want, 48);
    ramps(want, (const int[]){-1, 1, 0, 0}, 2);           /* B: \--- */
    shape(0x0B, want, 32);
    ramps(want, (const int[]){1, -1, 1, -1, 1, -1}, 3);   /* C: //// */
    shape(0x0C, want, 48);
    ramps(want, (const int[]){1, 0, 0, 0}, 2);            /* D: /--- */
    shape(0x0D, want, 32);
    ramps(want, (const int[]){1, 0, -1, 0, 1, 0}, 3);     /* E: /\/\ */
    shape(0x0E, want, 48);
}

static void test_mix(void)
{
    uint32_t level[ZX_AY_CHANNELS];
    uint16_t right, left;

    level[0] = level[1] = level[2] = ZX_AY_LEVEL_MAX;
    zx_ay_mix(level, TOP, &right, &left);
    CHECK_EQ(right, TOP - 1);
    CHECK_EQ(left, TOP - 1);
    level[1] = level[2] = 0;                  /* A alone: right only, 22 / 32 */
    zx_ay_mix(level, TOP, &right, &left);
    CHECK_EQ(left, 0);
    CHECK(right >= 686 && right <= 688);
    level[0] = 0;
    level[2] = ZX_AY_LEVEL_MAX;               /* C alone: both, 10 / 32 */
    zx_ay_mix(level, TOP, &right, &left);
    CHECK_EQ(right, left);
    CHECK(right >= 311 && right <= 313);
}

int main(void)
{
    test_reset_is_silent();
    test_tone_period();
    test_mixer_off_is_level();
    test_noise();
    test_envelope_shapes();
    test_mix();
    return check_done("test_ay");
}
