/* main.c -- the FujiNet ZX Spectrum card's RP2354B: core1 answers bus cycles, core0 runs
 * USB, the mailbox and the card service. What the card does is zx_card.h and
 * zx_service.c, the same C the MAME device and the host tests run.
 */

#include <string.h>

#include "hardware/flash.h"
#include "hardware/gpio.h"
#include "hardware/structs/sio.h"
#include "hardware/sync.h"
#include "hardware/timer.h"
#include "pico/multicore.h"
#include "pico/stdlib.h"
#include "tusb.h"

#include "fuji_clock.h"
#include "fuji_store.h"
#include "fuji_watchdog.h"
#include "fujibus_usb.h"
#include "fujinet.h"
#include "zx_card.h"
#include "zx_service.h"
#include "fujiconfigrom.h"
#include "fujizxrom.h"
#include "fujispectranet.h"
#include "zx_snflash.h"
#if FUJIZX_HARLEQUIN
#include "hardware/dma.h"
#include "hardware/pwm.h"
#include "zx_ay.h"
#endif

#define HIGH_GPIO_BIT(pin) (1u << ((pin) - 32u))

/* PWROK low this long is a Spectrum switched off, not a dip: CLK can't tell, as the
 * Investronica 128 has none on its edge. */
#define POWER_DEAD_US    300000

#define PRINT_TIMEOUT_MS 1000
#define ZX_JOY_BITS      0x1Fu     /* the 165's first five bits, in Kempston's 000FUDLR */

/* The saved settings: the flash's last sector, past the image store. */
#define SETTINGS_OFF     (PICO_FLASH_SIZE_BYTES - FLASH_SECTOR_SIZE)
#define SETTINGS_MAGIC   0x3153585Au /* "ZXS1" */

/* SpectraNet's saved flash, past the store; the sector below the settings says it is whole. */
#define SN_FLASH_OFF     (FUJI_STORE_FLASH_OFF + FUJI_STORE_FLASH_SIZE)
#define SN_MARK_OFF      (SETTINGS_OFF - FLASH_SECTOR_SIZE)
#define SN_MARK_MAGIC    0x4E53585Au /* "ZXSN" */

/* The 74LVC165's bits, first shifted out first; the ninth is its serial input. */
enum zx_shift_bit {
    ZX_SR_RIGHT = 0, ZX_SR_LEFT, ZX_SR_DOWN, ZX_SR_UP, ZX_SR_FIRE,
    ZX_SR_NMI_BUTTON, ZX_SR_DIP_PLUS3, ZX_SR_DIP_CARD_OFF, ZX_SR_DIP_KEMPSTON_OFF,
    ZX_SR_BITS,
};

typedef struct {
    uint32_t magic;
    uint8_t settings;
    uint8_t check;                 /* ~settings */
} saved_t;

static volatile bool reset_ended;  /* core1 -> core0 */

#if FUJIZX_HARLEQUIN
/* ---- Harlequin-FN: the ROM set and the AY (boards/fujizx_harlequin.h) ----
 * The ROM store: eight 64K sets at 1 MB, as Don Superfo's 29F040 holds them (four 16K banks
 * each, 1FFD bit 2 and 7FFD bit 4 choosing); tools/mkromstore.py makes it. The set is the
 * settings' bits 4-6; the FujiNet button held at power-on steps to the next one. */
#define ROMSTORE_OFF     0x00100000u
#define ROMSET_SIZE      0x10000u
#define ROMSETS          8u
#define SET_ROMSET_SHIFT 4u
#define SET_ROMSET_MASK  0x70u

/* /ROMCS reaches GP32 about 70 ns after /MREQ (Don's U22 and R7, a 2G17 and 1k): look this
 * many times, about 160 ns at five clocks a look, before leaving a ROM read to someone else. */
#define ROMCS_TRIES      8u

/* The AY: a sample every 4511 clocks (55.42 kHz, the AY's 1.7734 MHz / 32) by DMA from a ring
 * into the PWM slice, made AY_FILL samples ahead of the DMA. The model runs AY_LAG_US
 * behind the writes core1 stamps, so each write is in before the samples after it are made. */
_Static_assert(FUJI_SYS_CLOCK_KHZ == 250000, "AY_SAMPLE_CLOCKS assumes 250 MHz");
#define CLOCKS_PER_US    250u
#define AY_SAMPLE_CLOCKS 4511u
#define AY_PWM_WRAP      1023u
#define AY_PWM_TOP       1000u      /* full scale: the AY's own level at Don's mix nodes */
#define AY_BUF_LEN       1024u      /* samples; a power of two (the DMA ring)   */
#define AY_RING_BITS     12u        /* the ring in bytes: 4K                     */
#define AY_FILL          512u
#define AY_LAG_US        12000u

zx_ay_ring_t zx_ay_ring;
static uint8_t zx_sysrom[ROMSET_SIZE] __attribute__((aligned(4)));
static uint32_t ay_buf[AY_BUF_LEN] __attribute__((aligned(4 * AY_BUF_LEN)));   /* left << 16 | right */
static zx_ay_t ay_chip;
static int ay_dma = -1;
static unsigned ay_gen;             /* the next sample to make: its index in the ring */
static uint64_t ay_virtual;         /* that sample's time, in clocks (us x CLOCKS_PER_US) */
#endif

/* No address and /M1 pattern: bit 31 never comes from them. */
#define ZX_DECIDE_NONE   0x80000000u

/* ---- core1: the bus ---- */

/* The '245 turns toward the Spectrum before our pins drive, so it never fights them; its
 * OE drops at /RD's rising edge whatever core1 is doing. */
ZX_INLINE void data_drive(uint8_t value)
{
    uint32_t bits = (uint32_t)value << ZX_D0_PIN;

    sio_hw->gpio_clr = ZX_DATA_MASK & ~bits;
    sio_hw->gpio_set = bits | ZX_DRIVE_MASK;
    sio_hw->gpio_oe_set = ZX_DATA_MASK;
}

ZX_INLINE void data_release(void)
{
    sio_hw->gpio_oe_clr = ZX_DATA_MASK;
    sio_hw->gpio_clr = ZX_DRIVE_MASK;
}

/* The internal ROM is held off, and the through-port's A15 held high, while the window
 * is in; /NMI is held low while our NMI is up. */
ZX_INLINE void zx_outputs(void)
{
    if (zx_bus.paged && !zx_bus.all_ram) {
        sio_hw->gpio_set = ZX_ROMCS_MASK | ZX_DENY_MASK;
#ifdef ZX_ROM2OE_PIN
        if (zx_bus.rom2oe_on)
            sio_hw->gpio_hi_set = HIGH_GPIO_BIT(ZX_ROM2OE_PIN);
#endif
    } else {
        sio_hw->gpio_clr = ZX_ROMCS_MASK | ZX_DENY_MASK;
#ifdef ZX_ROM2OE_PIN
        sio_hw->gpio_hi_clr = HIGH_GPIO_BIT(ZX_ROM2OE_PIN);
#endif
    }
    if (zx_bus.nmi_pending)
        sio_hw->gpio_hi_set = HIGH_GPIO_BIT(ZX_NMI_PULL_PIN);
    else
        sio_hw->gpio_hi_clr = HIGH_GPIO_BIT(ZX_NMI_PULL_PIN);
}

/* An ENTER trap's outputs, raised while the address settles so /ROMCS is up before /MREQ
 * falls; zx_outputs() takes them down again if the cycle turns out to be no fetch. */
ZX_INLINE void window_early(void)
{
    sio_hw->gpio_set = ZX_ROMCS_MASK | ZX_DENY_MASK;
#ifdef ZX_ROM2OE_PIN
    if (zx_bus.rom2oe_on)
        sio_hw->gpio_hi_set = HIGH_GPIO_BIT(ZX_ROM2OE_PIN);
#endif
}

/* PWROK follows the edge's +5V. A Spectrum switched off holds its strobes low, so every
 * wait for a strobe also ends when PWROK falls. */
ZX_INLINE bool spectrum_powered(void)
{
    return (sio_hw->gpio_hi_in & HIGH_GPIO_BIT(ZX_PWROK_PIN)) != 0;
}

/* Drive nothing into a Spectrum that is off, through the bus or the pull-ups beside it,
 * until its +5V is back. */
ZX_INLINE void power_down(void)
{
    data_release();
    sio_hw->gpio_clr = ZX_ROMCS_MASK | ZX_DENY_MASK;
#ifdef ZX_ROM2OE_PIN
    sio_hw->gpio_hi_clr = HIGH_GPIO_BIT(ZX_ROM2OE_PIN) | HIGH_GPIO_BIT(ZX_NMI_PULL_PIN);
#else
    sio_hw->gpio_hi_clr = HIGH_GPIO_BIT(ZX_NMI_PULL_PIN);
#endif
    while (!spectrum_powered())
        ;
}

ZX_INLINE void wait_rd_high(void)
{
    while (!(sio_hw->gpio_in & ZX_RD_MASK) && spectrum_powered())
        ;
}

/* The data on the bus as /RD rises: the last sample taken while it was low. */
ZX_INLINE uint8_t read_data_until_rd_high(uint32_t pins)
{
    uint32_t prev;

    do {
        prev = pins;
        pins = sio_hw->gpio_in;
    } while (!(pins & ZX_RD_MASK) && spectrum_powered());
    return (uint8_t)(prev >> ZX_D0_PIN);
}

#if FUJIZX_HARLEQUIN
/* Don's decoder selects the ROM (special paging and an interface on the edge keep /ROMCS
 * high). */
ZX_INLINE bool rom_selected(void)
{
    for (unsigned tries = 0; tries < ROMCS_TRIES; tries++)
        if (!(sio_hw->gpio_hi_in & HIGH_GPIO_BIT(ZX_ROMCS_SENSE_PIN)))
            return true;
    return false;
}
#endif

/* A read of addr. A fetch's trap and byte were decided while the address settled, and the
 * trap is taken now that /MREQ says it is a fetch, unless the strobes came first. On
 * Harlequin-FN a ROM-set byte (sys) is driven only once /ROMCS says the ROM is selected. */
#if FUJIZX_HARLEQUIN
ZX_INLINE void memory_read(uint32_t pins, uint16_t addr, const uint8_t *ptr,
                           enum zx_trap_kind kind, bool decided, bool sys)
#else
ZX_INLINE void memory_read(uint32_t pins, uint16_t addr, const uint8_t *ptr,
                           enum zx_trap_kind kind, bool decided)
#endif
{
    bool fetch = !(pins & ZX_M1_MASK);
    bool take = decided && fetch;
    uint8_t data;

    if (!decided) {
        if (fetch && zx_m1(&zx_bus, addr))
            zx_outputs();
        ptr = zx_serve_ptr(&zx_bus, addr);
#if FUJIZX_HARLEQUIN
        sys = ptr == NULL;
        if (sys)
            ptr = zx_sysrom_ptr(&zx_bus, addr);
#endif
    }
#if FUJIZX_HARLEQUIN
    if (ptr && sys && !rom_selected())
        ptr = NULL;
#endif
    if (ptr) {
        data = *ptr;
        data_drive(data);
        if (take && zx_m1_take(&zx_bus, kind))
            zx_outputs();
        wait_rd_high();
        data_release();
    } else {
        if (take && zx_m1_take(&zx_bus, kind))
            zx_outputs();
        data = read_data_until_rd_high(pins);
    }
    if (zx_read_done(&zx_bus, addr, data, fetch))
        zx_outputs();
}

ZX_INLINE void io_read(uint16_t port)
{
    uint8_t data;

    if (zx_io_read(&zx_bus, port, &data)) {
        data_drive(data);
        wait_rd_high();
        data_release();
    } else {
        wait_rd_high();
    }
}

ZX_INLINE void write_cycle(uint32_t pins)
{
    uint32_t prev;
    uint16_t addr;
    uint8_t data;
    enum zx_event event;

    do {                               /* the last sample while /WR is low */
        prev = pins;
        pins = sio_hw->gpio_in;
    } while (!(pins & ZX_WR_MASK) && spectrum_powered());
    addr = (uint16_t)(prev & ZX_ADDR_MASK);
    data = (uint8_t)(prev >> ZX_D0_PIN);

    if (!(prev & ZX_MREQ_MASK)) {
        event = zx_mem_write(&zx_bus, addr, data);
        if (event != ZX_EV_NONE)
            zx_note(zx_bus.note_offset, zx_bus.slot_page[addr >> ZX_SLOT_SHIFT], data,
                    (uint8_t)event);
    } else if (!(prev & ZX_IORQ_MASK)) {
        event = zx_io_write(&zx_bus, addr, data);
#if FUJIZX_HARLEQUIN
        if (event == ZX_EV_AY) {
            zx_ay_note(timer_hw->timerawl, (uint8_t)zx_bus.note_offset,
                       zx_bus.ay_regs[zx_bus.note_offset]);
            event = ZX_EV_NONE;
        }
#endif
        if (event != ZX_EV_NONE)
            zx_note(addr, 0, data, (uint8_t)event);
        zx_outputs();
    }
}

/* /RESET is low: the Z80 does nothing until it rises, and core0 may change the mode
 * meanwhile, so the window is built as the reset ends. Power going instead ends it early. */
ZX_INLINE void spectrum_reset(void)
{
    uint32_t high;

    data_release();
    do {
        high = sio_hw->gpio_hi_in;
        if (!(high & HIGH_GPIO_BIT(ZX_PWROK_PIN)))
            return;
    } while (!(high & HIGH_GPIO_BIT(ZX_RESET_PIN)));
    zx_bus_reset(&zx_bus);
#if FUJIZX_HARLEQUIN
    if (zx_bus.ay_on)
        zx_ay_note(timer_hw->timerawl, ZX_AY_EV_RESET, 0);
#endif
    zx_outputs();
    reset_ended = true;
}

/* Between strobes the address and /M1 settle well before /MREQ and /RD fall: once two
 * samples agree, the trap is decided and the byte looked up, so a read only drives it.
 * /IORQ with /M1 instead is an interrupt acknowledge, which takes no trap. */
void __not_in_flash_func(zx_core1_main)(void)
{
    uint32_t prev = 0;
    uint32_t decided = ZX_DECIDE_NONE;
    enum zx_trap_kind kind = ZX_TRAP_NONE;
    const uint8_t *ptr = NULL;
#if FUJIZX_HARLEQUIN
    bool sys = false;                  /* ptr is the ROM set's: drive it only on /ROMCS */
#endif

    zx_outputs();
    for (;;) {
        uint32_t pins, key, high;
        uint16_t addr;

        __asm volatile("" ::: "memory");   /* core0 changes the mode under reset */
        pins = sio_hw->gpio_in;
        addr = (uint16_t)(pins & ZX_ADDR_MASK);
        key = pins & (ZX_ADDR_MASK | ZX_M1_MASK);

        if ((pins & (ZX_RD_MASK | ZX_WR_MASK)) == (ZX_RD_MASK | ZX_WR_MASK)) {
            if (key != (prev & (ZX_ADDR_MASK | ZX_M1_MASK))) {
                prev = pins;               /* still settling */
                continue;
            }
            if (key != decided) {
                decided = key;
                kind = (pins & ZX_M1_MASK) ? ZX_TRAP_NONE : zx_trap_kind(&zx_bus, addr);
                ptr = zx_m1_peek(&zx_bus, addr, kind);
#if FUJIZX_HARLEQUIN
                sys = ptr == NULL;
                if (sys)
                    ptr = zx_sysrom_ptr(&zx_bus, addr);
#endif
                if (kind == ZX_TRAP_ENTER)
                    window_early();
                continue;
            }
            if (kind != ZX_TRAP_NONE && !(pins & ZX_IORQ_MASK)) {
                kind = ZX_TRAP_NONE;
                ptr = zx_serve_ptr(&zx_bus, addr);
#if FUJIZX_HARLEQUIN
                sys = ptr == NULL;
                if (sys)
                    ptr = zx_sysrom_ptr(&zx_bus, addr);
#endif
                zx_outputs();
                continue;
            }
            high = sio_hw->gpio_hi_in;
            if (!(high & HIGH_GPIO_BIT(ZX_PWROK_PIN))) {
                power_down();
                decided = ZX_DECIDE_NONE;
            } else if (!(high & HIGH_GPIO_BIT(ZX_RESET_PIN))) {
                spectrum_reset();
                decided = ZX_DECIDE_NONE;
            }
            continue;
        }
        if (!(pins & ZX_RD_MASK)) {
            if (!(pins & ZX_MREQ_MASK))
#if FUJIZX_HARLEQUIN
                memory_read(pins, addr, ptr, kind, key == decided, sys);
#else
                memory_read(pins, addr, ptr, kind, key == decided);
#endif
            else if (!(pins & ZX_IORQ_MASK) && (pins & ZX_M1_MASK))
                io_read(addr);
            else
                wait_rd_high();
        } else {
            write_cycle(pins);
        }
        decided = ZX_DECIDE_NONE;          /* the cycle may have moved the window */
        kind = ZX_TRAP_NONE;
        prev = 0;
        if (!spectrum_powered())
            power_down();
    }
}

/* ---- core0 ---- */

static uint32_t now_ms(void)
{
    return to_ms_since_boot(get_absolute_time());
}

static void pull_reset(bool low)
{
    if (low)
        sio_hw->gpio_hi_set = HIGH_GPIO_BIT(ZX_RESET_PULL_PIN);
    else
        sio_hw->gpio_hi_clr = HIGH_GPIO_BIT(ZX_RESET_PULL_PIN);
}

static void print_bytes(const uint8_t *bytes, unsigned length)
{
    fb_reply_t reply;

    fujibus_transact(FUJI_DEVICEID_PRINTER, CMD_PRINTER_WRITE, NULL, 0, bytes,
                     (uint16_t)length, PRINT_TIMEOUT_MS, &reply);
}

static uint8_t load_settings(void)
{
    saved_t saved;

    memcpy(&saved, (const void *)(XIP_BASE + SETTINGS_OFF), sizeof(saved));
    if (saved.magic == SETTINGS_MAGIC && saved.check == (uint8_t)~saved.settings)
        return saved.settings;
    return ZX_SET_DEFAULT;
}

/* core1 runs from SRAM and never touches flash, so it keeps serving the bus. */
static void save_settings(uint8_t settings)
{
    uint8_t page[FLASH_PAGE_SIZE];
    saved_t saved = {SETTINGS_MAGIC, settings, (uint8_t)~settings};
    uint32_t irq;

    memset(page, 0xFF, sizeof(page));
    memcpy(page, &saved, sizeof(saved));
    irq = save_and_disable_interrupts();
    flash_range_erase(SETTINGS_OFF, FLASH_SECTOR_SIZE);
    flash_range_program(SETTINGS_OFF, page, sizeof(page));
    restore_interrupts(irq);
}

static const uint8_t *saved_sn_flash(void)
{
    uint32_t mark;

    memcpy(&mark, (const void *)(XIP_BASE + SN_MARK_OFF), sizeof(mark));
    return mark == SN_MARK_MAGIC ? (const uint8_t *)(XIP_BASE + SN_FLASH_OFF) : NULL;
}

/* The mark goes last, so a save cut short reads as no save at all. */
static void save_sn_flash(const uint8_t *image)
{
    uint8_t page[FLASH_PAGE_SIZE];
    uint32_t mark = SN_MARK_MAGIC;
    uint32_t irq;

    memset(page, 0xFF, sizeof(page));
    memcpy(page, &mark, sizeof(mark));
    irq = save_and_disable_interrupts();
    flash_range_erase(SN_MARK_OFF, FLASH_SECTOR_SIZE);
    flash_range_erase(SN_FLASH_OFF, ZX_SN_FLASH_SIZE);
    flash_range_program(SN_FLASH_OFF, image, ZX_SN_FLASH_SIZE);
    flash_range_program(SN_MARK_OFF, page, sizeof(page));
    restore_interrupts(irq);
}

/* The 165's inputs are low when pressed or closed. */
static uint16_t read_shift(void)
{
    uint16_t bits = 0;

    gpio_put(ZX_SR_LOAD_PIN, 0);
    busy_wait_us(1);
    gpio_put(ZX_SR_LOAD_PIN, 1);
    for (unsigned bit = 0; bit < ZX_SR_BITS; bit++) {
        if (!gpio_get(ZX_SR_DATA_PIN))
            bits |= (uint16_t)(1u << bit);
        gpio_put(ZX_SR_CLK_PIN, 1);
        busy_wait_us(1);
        gpio_put(ZX_SR_CLK_PIN, 0);
    }
    return bits;
}

static void poll_inputs(bool *nmi_button)
{
    uint16_t bits = read_shift();

    zx_bus.joystick = (uint8_t)(bits & ZX_JOY_BITS);
    *nmi_button = (bits & (1u << ZX_SR_NMI_BUTTON)) != 0;
}

static void pins_init(void)
{
    static const unsigned outputs[] = {
#ifdef ZX_ROM2OE_PIN
        ZX_DRIVE_PIN, ZX_ROMCS_PIN, ZX_DENY_PIN, ZX_ROM2OE_PIN, ZX_RESET_PULL_PIN,
#else
        ZX_DRIVE_PIN, ZX_ROMCS_PIN, ZX_DENY_PIN, ZX_RESET_PULL_PIN,
#endif
        ZX_NMI_PULL_PIN, ZX_EAR_PIN, ZX_SR_LOAD_PIN, ZX_SR_CLK_PIN, ZX_LED_PIN,
    };

    /* Inputs carry no pulls: RP2350 pads reset with pull-downs on, and erratum RP2350-E9
     * makes a pulled-down input latch near 2 V. */
    for (unsigned pin = ZX_A0_PIN; pin <= ZX_M1_PIN; pin++) {
        gpio_init(pin);
        gpio_disable_pulls(pin);
    }
    for (unsigned pin = ZX_CLK_PIN; pin <= ZX_RESET_PIN; pin++) {
        gpio_init(pin);
        gpio_disable_pulls(pin);
    }
    for (unsigned pin = ZX_SR_DATA_PIN; pin <= ZX_PWROK_PIN; pin++) {
        gpio_init(pin);
        gpio_disable_pulls(pin);
    }
#if FUJIZX_HARLEQUIN
    gpio_init(ZX_ROMCS_SENSE_PIN);         /* driven by a 2G17 through 1k: no pull */
    gpio_disable_pulls(ZX_ROMCS_SENSE_PIN);
#endif
    for (unsigned idx = 0; idx < sizeof(outputs) / sizeof(outputs[0]); idx++) {
        gpio_init(outputs[idx]);
        gpio_put(outputs[idx], outputs[idx] == ZX_SR_LOAD_PIN);
        gpio_set_dir(outputs[idx], GPIO_OUT);
    }
    for (unsigned pin = ZX_D0_PIN; pin < ZX_D0_PIN + 8; pin++)
        gpio_set_drive_strength(pin, GPIO_DRIVE_STRENGTH_4MA);
    gpio_set_dir_masked(ZX_DATA_MASK, 0);
}

/* A push drops the staged image before it writes (fujinet.c), so no store is ever busy. */
static bool store_busy(const uint8_t *base)
{
    (void)base;
    return false;
}

#if FUJIZX_HARLEQUIN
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

/* The saved set, or the next one with the button held (then saved); past an empty slot to the
 * next set the store has. In SRAM for core1; NULL with an empty store. */
static const uint8_t *load_romset(uint8_t *settings, bool step)
{
    unsigned set = (*settings & SET_ROMSET_MASK) >> SET_ROMSET_SHIFT;
    unsigned tries = 0;

    if (step)
        set = (set + 1u) & (ROMSETS - 1u);
    while (!romset_present(set) && ++tries < ROMSETS)
        set = (set + 1u) & (ROMSETS - 1u);
    if (!romset_present(set))
        return NULL;
    if (step) {
        *settings = (uint8_t)((*settings & ~SET_ROMSET_MASK) | (set << SET_ROMSET_SHIFT));
        save_settings(*settings);
    }
    memcpy(zx_sysrom, romset(set), ROMSET_SIZE);
    return zx_sysrom;
}

static unsigned ay_dma_pos(void)
{
    return (unsigned)((dma_hw->ch[ay_dma].read_addr - (uintptr_t)ay_buf) >> 2) & (AY_BUF_LEN - 1u);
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
#endif

static const zx_platform_t card_platform = {
    .pull_reset = pull_reset,
    .now_ms = now_ms,
    .print = print_bytes,
    .save_settings = save_settings,
    .link_up = fujibus_link_up,
    .transact = fujibus_transact,
    .saved_sn_flash = saved_sn_flash,
    .save_sn_flash = save_sn_flash,
};

int main(void)
{
    fuji_watchdog_t watchdog;
    uint16_t inputs;
    uint8_t forced = 0;
    bool plus3, nmi_button = false;

    fuji_clock_init();
    pins_init();
#if FUJIZX_HARLEQUIN
    pull_reset(true);                  /* the Z80 waits for its ROM */
#endif
    inputs = read_shift();
#if FUJIZX_HARLEQUIN
    /* JP_FLASH (RIGHT) and JP_AY (FIRE) bridged: Don's chips are fitted and answer. */
    uint8_t saved = load_settings();
    const uint8_t *sysrom = (inputs & (1u << ZX_SR_RIGHT)) ? NULL :
        load_romset(&saved, (inputs & (1u << ZX_SR_NMI_BUTTON)) != 0);
    bool ay_on = !(inputs & (1u << ZX_SR_FIRE));
    bool card_off = (inputs & (1u << ZX_SR_DIP_CARD_OFF)) != 0;

    if (card_off && !sysrom) {
        /* the flash in U2 is the ROM: card off as the card is (an AY in U54, or none) */
        pull_reset(false);
#else
    if (inputs & (1u << ZX_SR_DIP_CARD_OFF)) {
#endif
        /* Card off: every output stays low, so the Spectrum runs as if the card weren't
         * there; USB stays up so the ESP32 still finds the card. */
        tusb_init();
        for (;;)
            tud_task();
    }
    plus3 = (inputs & (1u << ZX_SR_DIP_PLUS3)) != 0;
    if (inputs & (1u << ZX_SR_DIP_KEMPSTON_OFF))
        forced = ZX_SET_KEMPSTON;

#if FUJIZX_HARLEQUIN
    zx_service_init(&card_platform, zx_fujinet_rom, ZX_FUJINET_ROM_SIZE, _configrom,
                    FUJI_CONFIGROM_SIZE, zx_spectranet_rom, saved, forced, plus3);
    /* after the service's init, which clears zx_bus; the Z80 is still held in reset */
    zx_bus.sysrom = sysrom;
    zx_bus.card_off = card_off;
    zx_bus.ay_on = ay_on;
    zx_rom_update(&zx_bus);
    if (ay_on)
        ay_start();
#else
    zx_service_init(&card_platform, zx_fujinet_rom, ZX_FUJINET_ROM_SIZE, _configrom,
                    FUJI_CONFIGROM_SIZE, zx_spectranet_rom, load_settings(), forced, plus3);
#endif
    fuji_store_init(store_busy);
    fuji_service_init();
    zx_repaint();
    fuji_watchdog_init(&watchdog, -1, ZX_PWROK_PIN, POWER_DEAD_US);
    multicore_launch_core1(zx_core1_main);
#if FUJIZX_HARLEQUIN
    pull_reset(false);                 /* core1 is serving: the Z80 may start */
#endif

    tusb_init();
    for (;;) {
        tud_task();
        zx_service();
        if (reset_ended) {
            reset_ended = false;
            zx_reset_seen();
        }
        if (fuji_watchdog_gone(&watchdog))
            zx_power_lost();
        poll_inputs(&nmi_button);
        if (zx_button(nmi_button))
            sio_hw->gpio_hi_set = HIGH_GPIO_BIT(ZX_NMI_PULL_PIN);
        gpio_put(ZX_LED_PIN, zx_bus.link_up);
        fuji_store_idle();
#if FUJIZX_HARLEQUIN
        if (zx_bus.ay_on)
            ay_service();
#endif
    }
    return 0;
}
