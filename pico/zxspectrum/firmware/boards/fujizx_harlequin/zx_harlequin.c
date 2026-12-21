/* zx_harlequin.c -- Harlequin-FN's core0 side (boards/fujizx_harlequin.h): the ROM set the RP
 * serves in Don Superfo's flash's place, the start-up that holds the Z80 until core1 serves
 * it, and the AY: core1's stamped register writes through zx_ay.c into one PWM slice by DMA.
 *
 * The ROM store: eight 64K sets at 1 MB, as his 29F040 holds them (four 16K banks each, 1FFD
 * bit 2 and 7FFD bit 4 choosing); tools/mkromstore.py makes it. The set in use is a sector of
 * its own above them; the FujiNet button held at power-on steps to the next one. */
#include <string.h>

#include "hardware/dma.h"
#include "hardware/flash.h"
#include "hardware/gpio.h"
#include "hardware/pwm.h"
#include "hardware/sync.h"
#include "pico/stdlib.h"

#include "zx_card.h"
#include "zx_harlequin.h"

#define ROMSTORE_OFF     0x00100000u
#define ROMSET_SIZE      0x10000u
#define ROMSETS          8u
/* the set in use: its number, then its complement */
#define ROMSELECT_OFF    (ROMSTORE_OFF + ROMSETS * ROMSET_SIZE)

/* The AY: a sample every 4511 clocks (55.42 kHz, the AY's 1.7734 MHz / 32) by DMA from a ring
 * into the PWM slice, made AY_FILL samples ahead of the DMA. The model runs AY_LAG_US behind
 * the writes core1 stamps, so each write is in before the samples after it are made. */
_Static_assert(FUJI_SYS_CLOCK_KHZ == 250000, "AY_SAMPLE_CLOCKS assumes 250 MHz");
#define CLOCKS_PER_US    250u
#define AY_SAMPLE_CLOCKS 4511u
#define AY_PWM_WRAP      1023u
#define AY_PWM_TOP       1000u      /* full scale: the AY's own level at Don's mix nodes */
#define AY_BUF_LEN       1024u      /* samples; a power of two (the DMA ring)   */
#define AY_RING_BITS     12u        /* the ring in bytes: 4K                     */
#define AY_FILL          512u
#define AY_LAG_US        12000u

zx_hq_t zx_hq;
zx_ay_ring_t zx_ay_ring;
static uint8_t zx_sysrom[ROMSET_SIZE] __attribute__((aligned(4)));
/* a sample a word: left << 16 | right, the slice's CC */
static uint32_t ay_buf[AY_BUF_LEN] __attribute__((aligned(4 * AY_BUF_LEN)));
static zx_ay_t ay_chip;
static int ay_dma = -1;
static unsigned ay_gen;             /* the next sample to make: its index in the ring */
static uint64_t ay_virtual;         /* that sample's time, in clocks (us x CLOCKS_PER_US) */
static const zx_platform_t *board_platform;

static const uint8_t *romset(unsigned set)
{
    return (const uint8_t *)(XIP_BASE + ROMSTORE_OFF + set * ROMSET_SIZE);
}

/* Erased flash reads FFh; a ROM's first byte is code (DI, F3h, in every Spectrum ROM). */
static bool romset_present(unsigned set)
{
    const uint8_t *rom = romset(set);

    return rom[0] != 0xFF || rom[1] != 0xFF;
}

static unsigned romselect_load(void)
{
    const uint8_t *sel = (const uint8_t *)(XIP_BASE + ROMSELECT_OFF);

    return (sel[0] < ROMSETS && sel[1] == (uint8_t)~sel[0]) ? sel[0] : 0u;
}

/* Before core1 runs: nothing reads the flash meanwhile. */
static void romselect_save(unsigned set)
{
    uint8_t page[FLASH_PAGE_SIZE];
    uint32_t irq;

    memset(page, 0xFF, sizeof(page));
    page[0] = (uint8_t)set;
    page[1] = (uint8_t)~set;
    irq = save_and_disable_interrupts();
    flash_range_erase(ROMSELECT_OFF, FLASH_SECTOR_SIZE);
    flash_range_program(ROMSELECT_OFF, page, sizeof(page));
    restore_interrupts(irq);
}

/* The chosen set, or the next one with the button held (then kept); past an empty slot to the
 * next set the store has. Copied to SRAM for core1; NULL with an empty store. */
static const uint8_t *load_romset(bool step)
{
    unsigned set = romselect_load();
    unsigned tries = 0;

    if (step)
        set = (set + 1u) & (ROMSETS - 1u);
    while (!romset_present(set) && ++tries < ROMSETS)
        set = (set + 1u) & (ROMSETS - 1u);
    if (!romset_present(set))
        return NULL;
    if (step)
        romselect_save(set);
    memcpy(zx_sysrom, romset(set), ROMSET_SIZE);
    return zx_sysrom;
}

static unsigned ay_dma_pos(void)
{
    uintptr_t read = dma_hw->ch[ay_dma].read_addr;

    return (unsigned)((read - (uintptr_t)ay_buf) >> 2) & (AY_BUF_LEN - 1u);
}

/* One PWM slice at 244 kHz (wrap 1023), right on channel A (GP44), left on B (GP45): one DMA
 * channel paced by a DMA timer at the sample rate writes both levels a sample. */
static void ay_start(void)
{
    _Static_assert(ZX_AY_PWM_L_PIN == ZX_AY_PWM_R_PIN + 1u && !(ZX_AY_PWM_R_PIN & 1u),
                   "the AY's PWM pins are one slice's A and B");
    uint slice = pwm_gpio_to_slice_num(ZX_AY_PWM_R_PIN);
    pwm_config cfg = pwm_get_default_config();
    int timer = dma_claim_unused_timer(true);
    int chan = dma_claim_unused_channel(true);
    dma_channel_config dcfg = dma_channel_get_default_config((uint)chan);

    zx_ay_reset(&ay_chip);
    memset(ay_buf, 0, sizeof(ay_buf));
    dma_timer_set_fraction((uint)timer, 1, AY_SAMPLE_CLOCKS);
    pwm_config_set_wrap(&cfg, AY_PWM_WRAP);
    pwm_init(slice, &cfg, true);
    gpio_set_function(ZX_AY_PWM_R_PIN, GPIO_FUNC_PWM);
    gpio_set_function(ZX_AY_PWM_L_PIN, GPIO_FUNC_PWM);
    channel_config_set_transfer_data_size(&dcfg, DMA_SIZE_32);
    channel_config_set_read_increment(&dcfg, true);
    channel_config_set_write_increment(&dcfg, false);
    channel_config_set_ring(&dcfg, false, AY_RING_BITS);
    channel_config_set_dreq(&dcfg, dma_get_timer_dreq((uint)timer));
    dma_channel_configure((uint)chan, &dcfg, &pwm_hw->slice[slice].cc, ay_buf,
                          dma_encode_endless_transfer_count(), true);
    ay_dma = chan;
    ay_gen = 0;
    ay_virtual = (time_us_64() - AY_LAG_US) * CLOCKS_PER_US;
}

/* The writes whose time has come: core1's 32-bit stamps are recent, so their 64-bit times
 * follow from now. */
static void ay_apply_due(uint64_t now)
{
    uint32_t now32 = (uint32_t)now;

    while (zx_ay_ring.tail != zx_ay_ring.head) {
        uint16_t tail = zx_ay_ring.tail;
        volatile zx_ay_event_t *event = &zx_ay_ring.buf[tail];
        uint64_t when = (now - (uint32_t)(now32 - event->stamp)) * CLOCKS_PER_US;

        if (when > ay_virtual)
            break;
        if (event->reg == ZX_AY_EV_RESET)
            zx_ay_reset(&ay_chip);
        else
            zx_ay_write(&ay_chip, event->reg, event->value);
        zx_ay_ring.tail = (uint16_t)((tail + 1u) & (ZX_AY_RING_LEN - 1u));
    }
}

/* Keep the ring AY_FILL samples ahead of the DMA. Held up longer than that (a flash write),
 * the DMA has passed us: start again from where it is. */
static void ay_service(void)
{
    uint64_t now = time_us_64();
    unsigned pos = ay_dma_pos();
    unsigned ahead = (ay_gen - pos) & (AY_BUF_LEN - 1u);

    if (ahead > AY_FILL) {
        ay_gen = pos;
        ay_virtual = (now - AY_LAG_US) * CLOCKS_PER_US;
        ahead = 0;
    }
    while (ahead < AY_FILL) {
        uint32_t level[ZX_AY_CHANNELS];
        uint16_t right, left;

        ay_apply_due(now);
        zx_ay_sample(&ay_chip, level);
        zx_ay_mix(level, AY_PWM_TOP, &right, &left);
        ay_buf[ay_gen] = right | ((uint32_t)left << 16);
        ay_gen = (ay_gen + 1u) & (AY_BUF_LEN - 1u);
        ay_virtual += AY_SAMPLE_CLOCKS;
        ahead++;
    }
}

bool zx_hq_start(bool flash_fitted, bool ay_fitted, bool card_off, bool step,
                 const zx_platform_t *platform)
{
    board_platform = platform;
    platform->pull_reset(true);        /* the Z80 waits for its ROM */
    gpio_init(ZX_ROMCS_SENSE_PIN);     /* driven by a 2G17 through 1k: no pull */
    gpio_disable_pulls(ZX_ROMCS_SENSE_PIN);
    zx_hq.sysrom = flash_fitted ? NULL : load_romset(step);
    zx_hq.ay_on = !ay_fitted;
    zx_hq.card_off = card_off;
    if (card_off && !zx_hq.sysrom) {
        platform->pull_reset(false);   /* the flash in U2 is the ROM: off as the card is */
        return true;
    }
    if (zx_hq.ay_on)
        ay_start();
    return false;
}

void zx_board_running(void)
{
    board_platform->pull_reset(false);
}

void zx_board_service(void)
{
    if (zx_hq.ay_on)
        ay_service();
}
