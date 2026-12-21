/* zx_ay.h -- the AY-3-8910 the RP plays on Harlequin-FN when Don Superfo's U54 socket is
 * empty. core1 decodes the AY's ports and keeps its registers (zx_card.h); every write also
 * goes to core0 through zx_ay_ring, stamped with the microsecond timer. core0 runs the model
 * below one sample at a time, at the AY's clock / 32, into two PWM outputs mixed A + C (right)
 * and B + C (left) the way Don's 1k / 2.2k resistors mix them. Plain C: the host tests run it.
 */
#ifndef ZX_AY_H
#define ZX_AY_H

#include <stdbool.h>
#include <stdint.h>

#include "zx_inline.h"

#define ZX_AY_REGS       16u
#define ZX_AY_CHANNELS   3u
#define ZX_AY_RING_LEN   512u      /* a power of two: it wraps by a mask        */
#define ZX_AY_EV_RESET   0xFFu     /* an event's register: /RESET cleared them all */
#define ZX_AY_LEVEL_MAX  65535u

enum zx_ay_reg {
    ZX_AY_NOISE = 6,
    ZX_AY_MIXER = 7,               /* bits 0-2 tone off, 3-5 noise off, 6-7 port A / B out */
    ZX_AY_AMP_A = 8,               /* bit 4: follow the envelope                */
    ZX_AY_ENV_FINE = 11,
    ZX_AY_ENV_COARSE = 12,
    ZX_AY_ENV_SHAPE = 13,
    ZX_AY_PORT_A = 14,
    ZX_AY_PORT_B = 15,
};

enum zx_ay_shape {
    ZX_AY_HOLD = 0x01,
    ZX_AY_ALTERNATE = 0x02,
    ZX_AY_ATTACK = 0x04,
    ZX_AY_CONTINUE = 0x08,
};

/* The bits each register keeps of a write, the chip's own widths: coarse tone periods and the
 * envelope shape 4, the noise period and the amplitudes 5. No table: core1 inlines this, and
 * on Harlequin-FN a table would sit in flash. */
ZX_INLINE uint8_t zx_ay_mask(unsigned reg)
{
    if ((reg < ZX_AY_NOISE && (reg & 1u)) || reg == ZX_AY_ENV_SHAPE)
        return 0x0F;
    if (reg == ZX_AY_NOISE || (reg >= ZX_AY_AMP_A && reg < ZX_AY_ENV_FINE))
        return 0x1F;
    return 0xFF;
}

typedef struct {
    uint32_t stamp;                /* timer microseconds, when core1 saw the write */
    uint8_t reg, value;
} zx_ay_event_t;

typedef struct {
    volatile zx_ay_event_t buf[ZX_AY_RING_LEN];
    volatile uint16_t head;        /* written by core1 only                     */
    volatile uint16_t tail;        /* written by core0 only                     */
} zx_ay_ring_t;

extern zx_ay_ring_t zx_ay_ring;

/* core1: one register write for core0's model; inlined into the bus loop. */
ZX_INLINE void zx_ay_note(uint32_t stamp, uint8_t reg, uint8_t value)
{
    uint16_t head = zx_ay_ring.head;
    uint16_t next = (uint16_t)((head + 1u) & (ZX_AY_RING_LEN - 1u));

    if (next == zx_ay_ring.tail)
        return;                        /* core0 fell behind: drop, don't wrap */
    zx_ay_ring.buf[head].stamp = stamp;
    zx_ay_ring.buf[head].reg = reg;
    zx_ay_ring.buf[head].value = value;
    __atomic_thread_fence(__ATOMIC_RELEASE);
    zx_ay_ring.head = next;
}

typedef struct {
    uint8_t regs[ZX_AY_REGS];
    uint16_t tone_count[ZX_AY_CHANNELS];
    uint8_t tone_high;             /* bit n: channel n's square wave is high    */
    uint8_t noise_count;
    uint8_t half;                  /* noise and envelope step at half the tone rate */
    uint32_t lfsr;                 /* 17 bits; bit 0 is the noise               */
    uint16_t env_count;
    uint8_t env_pos;               /* 0-15 through the current ramp             */
    uint8_t env_flip;              /* 0 rising, 15 falling: level = pos ^ flip  */
    bool env_hold;
} zx_ay_t;

/* /RESET: every register 0, silence. */
void zx_ay_reset(zx_ay_t *chip);

void zx_ay_write(zx_ay_t *chip, unsigned reg, uint8_t value);

/* One sample, four ticks of the tone counters (the AY's clock / 8): each channel's level,
 * 0-ZX_AY_LEVEL_MAX, averaged over the four. */
void zx_ay_sample(zx_ay_t *chip, uint32_t level[ZX_AY_CHANNELS]);

/* Two outputs from three channels as Don's resistors mix them (A and B through 1k, C through
 * 2.2k into both), scaled to 0-top. */
void zx_ay_mix(const uint32_t level[ZX_AY_CHANNELS], uint16_t top, uint16_t *right,
               uint16_t *left);

#endif /* ZX_AY_H */
