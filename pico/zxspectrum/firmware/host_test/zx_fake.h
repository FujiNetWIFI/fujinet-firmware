/* zx_fake.h -- the platform zx_service.c gets in the host tests: a clock the test moves,
 * and records of the resets, prints and settings it asked for. */
#ifndef ZX_FAKE_H
#define ZX_FAKE_H

#include <string.h>

#include "zx_service.h"
#include "zx_snflash.h"

static uint32_t fake_ms;
static int fake_reset_low;
static int fake_resets;
static uint8_t fake_printed[8192];
static unsigned fake_print_len;
static int fake_saved = -1;
static unsigned fake_hotspots;
static uint16_t fake_hotspot_last;

static void fake_pull_reset(bool low)
{
    if (low && !fake_reset_low)
        fake_resets++;
    fake_reset_low = low;
}

static uint32_t fake_now_ms(void)
{
    return fake_ms;
}

static void fake_print(const uint8_t *bytes, unsigned length)
{
    if (fake_print_len + length <= sizeof(fake_printed)) {
        memcpy(fake_printed + fake_print_len, bytes, length);
        fake_print_len += length;
    }
}

static void fake_save(uint8_t settings)
{
    fake_saved = settings;
}

/* zx_service.c hands mailbox writes to fujimail; here they are only counted. */
void fujimail_read_hotspot(uint16_t offset)
{
    fake_hotspots++;
    fake_hotspot_last = offset;
}

static bool fake_link_up(void)
{
    return true;
}

/* No FujiNet behind it: test_w5100 drives the W5100 against one of its own. */
static fb_status_t fake_transact(uint8_t device, uint8_t command, const fb_param_t *params,
                                 unsigned nparams, const uint8_t *payload, uint16_t length,
                                 uint32_t timeout_ms, fb_reply_t *reply)
{
    (void)device, (void)command, (void)params, (void)nparams;
    (void)payload, (void)length, (void)timeout_ms, (void)reply;
    return FB_ENOLINK;
}

/* SpectraNet's flash: the image as shipped, and the card's saved copy. */
static uint8_t fake_sn[ZX_SN_FLASH_SIZE];
static uint8_t fake_sn_saved[ZX_SN_FLASH_SIZE];
static bool fake_sn_have_saved;
static int fake_sn_saves;

static const uint8_t *fake_saved_sn(void)
{
    return fake_sn_have_saved ? fake_sn_saved : NULL;
}

static void fake_save_sn(const uint8_t *image)
{
    memcpy(fake_sn_saved, image, sizeof(fake_sn_saved));
    fake_sn_have_saved = true;
    fake_sn_saves++;
}

static const zx_platform_t fake_platform = {
    .pull_reset = fake_pull_reset,
    .now_ms = fake_now_ms,
    .print = fake_print,
    .save_settings = fake_save,
    .link_up = fake_link_up,
    .transact = fake_transact,
    .saved_sn_flash = fake_saved_sn,
    .save_sn_flash = fake_save_sn,
};

/* A ROM of 3 pages, each byte its page number in the high nibble and the offset's low
 * nibble, so a read says where it came from. */
static uint8_t fake_rom[3 * ZX_SLOT_SIZE];
static uint8_t fake_config[ZX_SLOT_SIZE];

static void fake_init(uint8_t model)
{
    for (unsigned idx = 0; idx < sizeof(fake_rom); idx++)
        fake_rom[idx] = (uint8_t)(((idx / ZX_SLOT_SIZE) << 4) | (idx & 0x0F));
    memset(fake_config, 0xC5, sizeof(fake_config));
    fake_ms = 1000;
    fake_reset_low = 0;
    fake_resets = 0;
    fake_print_len = 0;
    fake_saved = -1;
    fake_hotspots = 0;
    for (unsigned idx = 0; idx < sizeof(fake_sn); idx++)
        fake_sn[idx] = (uint8_t)((idx >> 12) | 0x80);
    fake_sn_have_saved = false;
    fake_sn_saves = 0;
    zx_service_init(&fake_platform, fake_rom, sizeof(fake_rom), fake_config,
                    sizeof(fake_config), fake_sn, ZX_SET_DEFAULT, 0, false);
    if (model != ZX_MODEL_UNKNOWN)
        zx_set_model(model);
}

/* The bus seen from core1, as main.c runs a read: a fetch's trap is decided while the address
 * settles and taken with the read. Returns the byte, or -1 if the card doesn't drive. */
static int fake_read(uint16_t addr, bool fetch, uint8_t internal)
{
    enum zx_trap_kind kind = fetch ? zx_trap_kind(&zx_bus, addr) : ZX_TRAP_NONE;
    const uint8_t *ptr = zx_m1_peek(&zx_bus, addr, kind);
    uint8_t data = ptr ? *ptr : internal;

    if (fetch)
        zx_m1_take(&zx_bus, kind);
    zx_read_done(&zx_bus, addr, data, fetch);
    return ptr ? data : -1;
}

/* An interrupt acknowledge: /M1 with PC on the bus, decided like a fetch, then /IORQ and no
 * read, so nothing is taken. */
static inline void fake_inta(uint16_t addr)
{
    (void)zx_m1_peek(&zx_bus, addr, zx_trap_kind(&zx_bus, addr));
}

static int fake_in(uint16_t port)
{
    uint8_t data;

    return zx_io_read(&zx_bus, port, &data) ? data : -1;
}

/* A Z80 write as core1 makes it: stored or not, then noted for core0. */
static inline void fake_write(uint16_t addr, uint8_t data)
{
    int event = zx_mem_write(&zx_bus, addr, data);

    if (event != ZX_EV_NONE)
        zx_note(zx_bus.note_offset, zx_bus.slot_page[addr >> ZX_SLOT_SHIFT], data,
                (uint8_t)event);
}

static inline void fake_out(uint16_t port, uint8_t data)
{
    int event = zx_io_write(&zx_bus, port, data);

    if (event != ZX_EV_NONE)
        zx_note(port, 0, data, (uint8_t)event);
}

/* A /RESET as core1 sees it end. */
static void fake_spectrum_reset(void)
{
    zx_bus_reset(&zx_bus);
}

#endif
