/* zx_service.c -- core0's half of the card. Everything core1 serves is set up here, and
 * every change of mode happens with the Spectrum held in reset, so core1 picks it up when
 * the reset ends and never sees a half-made window.
 */

#include <string.h>

#include "zx_service.h"
#include "fujimail.h"

zx_bus_t zx_bus;
zx_ring_t zx_ring;
uint8_t zx_arena[FN_ARENA_SIZE];

static uint8_t card_ram[ZX_RAM_SIZE];
/* The cartridge, as core1 can't serve the store's flash; in SpectraNet mode, its flash. */
static uint8_t stage[ZX_STAGE_BUF];
static const uint8_t *page_rd[ZX_PAGES];
static uint8_t *page_wr[ZX_PAGES];
static uint8_t trap_map[ZX_TRAP_MAP_SIZE];

static const zx_platform_t *plat;
static const uint8_t *rom_image, *config_image, *sn_image;
static unsigned rom_size, config_size;
static uint8_t settings, forced_off;
static bool plus3_dip;

static const uint8_t *staged;               /* a cartridge, or NULL */

static uint8_t card_args[8];
static uint8_t card_cmd;

static uint8_t print_buf[ZX_PRINT_MAX];
static unsigned print_len;
static uint32_t print_last_ms;

static uint8_t band[8][ZX_PRN_ROW_BYTES];
static unsigned band_rows;
static bool band_job;

static bool resetting;
static uint32_t reset_until;

static bool sn_unsaved;
static uint32_t sn_write_ms;
static bool button_down, button_long;
static uint32_t button_ms;

/* ---------------- the window's memory ---------------- */

static void map_image(uint8_t first, unsigned count, const uint8_t *image, unsigned size)
{
    for (unsigned idx = 0; idx < count; idx++) {
        unsigned offset = idx * ZX_SLOT_SIZE;
        page_rd[first + idx] = offset + ZX_SLOT_SIZE <= size ? image + offset : NULL;
        page_wr[first + idx] = NULL;
    }
}

static void map_pages(void)
{
    memset(page_rd, 0, sizeof(page_rd));
    memset(page_wr, 0, sizeof(page_wr));
    map_image(ZX_PAGE_ROM, ZX_ROM_PAGES, rom_image, rom_size);
    map_image(ZX_PAGE_CONFIG, ZX_CONFIG_PAGES, config_image, config_size);
    page_rd[ZX_PAGE_MAILBOX] = zx_arena;
    for (unsigned idx = 0; idx < ZX_STAGE_PAGES; idx++)
        page_rd[ZX_PAGE_STAGE + idx] = stage + idx * ZX_SLOT_SIZE;
    for (unsigned idx = 0; idx < ZX_RAM_PAGES; idx++) {
        page_rd[ZX_PAGE_RAM + idx] = card_ram + idx * ZX_SLOT_SIZE;
        page_wr[ZX_PAGE_RAM + idx] = card_ram + idx * ZX_SLOT_SIZE;
    }
}

/* SpectraNet's map: its flash where our ROM was, written only through its commands, and
 * the W5100's 32K. The stage's buffer holds the flash, so nothing is staged meanwhile. */
static void map_spectranet(void)
{
    for (unsigned idx = 0; idx < ZX_ROM_PAGES; idx++) {
        page_rd[ZX_PAGE_ROM + idx] = stage + idx * ZX_SLOT_SIZE;
        page_wr[ZX_PAGE_ROM + idx] = NULL;
    }
    for (unsigned idx = 0; idx < ZX_W5100_SIZE / ZX_SLOT_SIZE; idx++) {
        page_rd[ZX_PAGE_W5100 + idx] = zx_w5100 + idx * ZX_SLOT_SIZE;
        page_wr[ZX_PAGE_W5100 + idx] = zx_w5100 + idx * ZX_SLOT_SIZE;
    }
    page_wr[ZX_PAGE_W5100] = NULL;              /* the registers: zx_sn_reg_write() stores */
    zx_bus.sn_regs = zx_w5100;
    for (unsigned idx = 0; idx < ZX_STAGE_PAGES; idx++)
        page_rd[ZX_PAGE_STAGE + idx] = NULL;
}

static void mark_trap(uint16_t addr)
{
    trap_map[addr >> 3] |= (uint8_t)(1u << (addr & 7));
}

static void map_traps(void)
{
    static const uint16_t fixed[] = {ZX_TRAP_RST8, ZX_TRAP_NMI, ZX_TRAP_EXIT};

    memset(trap_map, 0, sizeof(trap_map));
    for (unsigned idx = 0; idx < sizeof(fixed) / sizeof(fixed[0]); idx++)
        mark_trap(fixed[idx]);
    for (unsigned addr = ZX_TRAP_ENTRY; addr < ZX_WINDOW_TOP; addr++)
        mark_trap((uint16_t)addr);
}

static uint8_t live_settings(void)
{
    return (uint8_t)(settings & ~forced_off);
}

static void apply_settings(void)
{
    uint8_t live = live_settings();

    zx_bus.rst8_on = (live & ZX_SET_RST8) != 0;
    zx_bus.zxprinter_on = (live & ZX_SET_ZXPRINTER) != 0;
    zx_bus.kempston_on = (live & ZX_SET_KEMPSTON) != 0;
    zx_poke(FN_R_SETTINGS, live);
    zx_poke(FN_R_FORCED, forced_off);
}

/* ---------------- resets ---------------- */

/* Hold the Spectrum in reset; zx_service() lets go after ZX_RESET_MS, and core1 builds
 * the window for the mode in force when the reset ends. */
static void hold_reset(void)
{
    resetting = true;
    reset_until = plat->now_ms() + ZX_RESET_MS;
    plat->pull_reset(true);
}

static void save_sn_flash(void)
{
    if (sn_unsaved && plat->save_sn_flash)
        plat->save_sn_flash(stage);
    sn_unsaved = false;
}

static void to_native(bool paged)
{
    if (zx_bus.mode == ZX_MODE_SPECTRANET) {
        save_sn_flash();
        zx_w5100_reset();
        map_pages();
    }
    zx_bus.mode = ZX_MODE_NATIVE;
    zx_bus.reset_paged = paged;
    zx_poke(FN_R_MODE, ZX_MODE_NATIVE);
}

/* The flash as it was last saved, or as SpectraNet ships it. */
static void to_spectranet(void)
{
    const uint8_t *saved = plat->saved_sn_flash ? plat->saved_sn_flash() : NULL;

    memcpy(stage, saved ? saved : sn_image, ZX_SN_FLASH_SIZE);
    zx_snflash_init(stage);
    zx_w5100_reset();
    map_spectranet();
    zx_stage_image(NULL, 0);
    zx_bus.mode = ZX_MODE_SPECTRANET;
    zx_bus.reset_paged = false;
    zx_poke(FN_R_MODE, ZX_MODE_SPECTRANET);
}

void zx_start(void)
{
    if ((live_settings() & ZX_SET_SPECTRANET) && sn_image)
        to_spectranet();
    else
        to_native(true);
}

/* The cartridge is the Spectrum's ROM from reset. */
static void boot_cartridge(void)
{
    to_native(false);                       /* SpectraNet's flash shares the stage */
    memcpy(stage, staged, ZX_STAGE_SIZE);
    zx_bus.mode = ZX_MODE_CARTRIDGE;
    zx_bus.reset_paged = false;
    zx_poke(FN_R_MODE, ZX_MODE_CARTRIDGE);
}

/* The ROM's first bytes say which machine this is. */
static uint8_t model_of(const uint8_t *bytes)
{
    static const uint8_t rom48[] = {0xF3, 0xAF, 0x11, 0xFF};
    static const uint8_t rom128[] = {0xF3, 0x01, 0x2B, 0x69};
    static const uint8_t rom_plus3[] = {0xF3, 0x01, 0x03, 0x6C};

    if (memcmp(bytes, rom_plus3, ZX_BOOT_BYTES) == 0)
        return ZX_MODEL_PLUS3;
    if (memcmp(bytes, rom128, ZX_BOOT_BYTES) == 0)
        return ZX_MODEL_128K;
    if (memcmp(bytes, rom48, ZX_BOOT_BYTES) == 0)
        return ZX_MODEL_48K;
    return ZX_MODEL_UNKNOWN;
}

void zx_set_model(uint8_t model)
{
    zx_bus.model = model;
    zx_bus.rom2oe_on = model == ZX_MODEL_PLUS3 || plus3_dip;
    zx_rom_update(&zx_bus);
    zx_poke(FN_R_MODEL, model);
}

/* First boot after power-on: the card stays out of the way while the ROM reads its first
 * bytes, then restarts the Spectrum into CONFIG. A ROM it doesn't know is a +3's if the boot
 * wrote 1FFD, a 128K's if it wrote 7FFD, else a 48K's. */
static void check_fingerprint(void)
{
    uint8_t model;

    if (zx_bus.model != ZX_MODEL_UNKNOWN || zx_bus.boot_count < ZX_BOOT_BYTES || resetting)
        return;
    model = model_of(zx_bus.boot_bytes);
    if (model == ZX_MODEL_UNKNOWN)
        model = zx_bus.saw_1ffd   ? ZX_MODEL_PLUS3
                : zx_bus.saw_7ffd ? ZX_MODEL_128K
                                  : ZX_MODEL_48K;
    zx_set_model(model);
    hold_reset();
    zx_start();
}

/* core1 has already let go of the bus (PWROK fell); this forgets the machine and its image. */
void zx_power_lost(void)
{
    zx_set_model(ZX_MODEL_UNKNOWN);
    to_native(false);
    zx_bus.paged = false;
    zx_bus.leave_after = false;
    zx_bus.nmi_pending = false;
    zx_bus.boot_count = 0;
    zx_stage_image(NULL, 0);
}

bool zx_button(bool pressed)
{
    bool press = pressed && !button_down;

    if (press) {
        button_ms = plat->now_ms();
        button_long = false;
    }
    button_down = pressed;
    if (pressed && !button_long && plat->now_ms() - button_ms >= ZX_LONG_PRESS_MS) {
        button_long = true;
        if (zx_bus.mode == ZX_MODE_SPECTRANET) {
            hold_reset();
            to_native(true);
        }
    }
    /* Our ROM and CONFIG run in the window: the menu's Return would page out under them */
    if (press && zx_bus.mode == ZX_MODE_NATIVE && zx_bus.paged)
        press = false;
    if (press)
        zx_bus.nmi_pending = true;
    return press;
}

/* SpectraNet's W5100 resets with the Spectrum. */
void zx_reset_seen(void)
{
    if (zx_bus.mode == ZX_MODE_SPECTRANET)
        zx_w5100_reset();
}

/* ---------------- the staged image and card commands ---------------- */

/* The ESP32 sends a 16K .rom as it is (lib/media/rom/ZXSpectrumROM). */
void zx_stage_image(const uint8_t *image, uint32_t length)
{
    staged = image != NULL && length == ZX_STAGE_SIZE ? image : NULL;
    zx_poke(FN_R_KIND, staged ? ZX_KIND_CARTRIDGE : ZX_KIND_NONE);
}

/* The Z80 is reset first, so the new mode never meets a running program. */
static uint8_t card_reset(uint8_t target)
{
    if (target > ZX_RESET_STAGED)
        return ZX_CERR_BADCMD;
    if (target == ZX_RESET_STAGED && staged == NULL)
        return ZX_CERR_NOIMAGE;
    hold_reset();
    if (target == ZX_RESET_STAGED)
        boot_cartridge();
    else
        to_native(target == ZX_RESET_CONFIG);
    return ZX_CERR_OK;
}

static void run_card_command(void)
{
    uint8_t err = ZX_CERR_BADCMD;

    switch (card_cmd) {
    case ZX_CMD_RESET:
        err = card_reset(card_args[0]);
        break;
    case ZX_CMD_SETTINGS:
        settings = (uint8_t)((settings | card_args[0]) & ~card_args[1]);
        apply_settings();
        plat->save_settings(settings);
        err = ZX_CERR_OK;
        break;
    default:
        break;
    }
    zx_poke(FN_R_CMD_ERR, err);
}

void zx_own_register(uint8_t reg, uint8_t value)
{
    if (reg >= FN_REG_CARD_ARG && reg < FN_REG_CARD_ARG + sizeof(card_args)) {
        card_args[reg - FN_REG_CARD_ARG] = value;
    } else if (reg == FN_REG_CARD_CMD) {
        card_cmd = value;
    } else if (reg == FN_REG_CARD_SEQ) {
        run_card_command();
        zx_poke(FN_R_CMD_SEQ, value);
    }
}

/* ---------------- printers ---------------- */

static void print_flush(void)
{
    if (print_len == 0)
        return;
    plat->print(print_buf, print_len);
    print_len = 0;
}

static void print_byte(uint8_t data)
{
    print_buf[print_len++] = data;
    print_last_ms = plat->now_ms();
    if (print_len == sizeof(print_buf) || data == '\n')
        print_flush();
}

static void print_bytes(const uint8_t *bytes, unsigned length)
{
    for (unsigned idx = 0; idx < length; idx++)
        print_byte(bytes[idx]);
}

/* Eight ZX Printer rows become one Epson bit-image band: ESC K, 256 columns of eight
 * dots, top dot in bit 7, at 8/72" line spacing so bands butt together. */
static void band_flush(void)
{
    static const uint8_t spacing[] = {0x1B, '3', 24};
    static const uint8_t image[] = {0x1B, 'K', 0x00, 0x01};
    static const uint8_t newline[] = {'\r', '\n'};

    if (band_rows == 0)
        return;
    if (!band_job) {
        print_bytes(spacing, sizeof(spacing));
        band_job = true;
    }
    print_bytes(image, sizeof(image));
    for (unsigned col = 0; col < ZX_PRN_ROW_BYTES * 8; col++) {
        uint8_t dots = 0;
        for (unsigned row = 0; row < band_rows; row++)
            if (band[row][col >> 3] & (0x80u >> (col & 7)))
                dots |= (uint8_t)(0x80u >> row);
        print_byte(dots);
    }
    print_bytes(newline, sizeof(newline));
    band_rows = 0;
}

static void take_zx_rows(void)
{
    while (zx_bus.prn_tail != zx_bus.prn_head) {
        memcpy(band[band_rows++], zx_bus.prn_rows[zx_bus.prn_tail], ZX_PRN_ROW_BYTES);
        zx_bus.prn_tail = (uint8_t)((zx_bus.prn_tail + 1u) & (ZX_PRN_ROWS - 1u));
        if (band_rows == 8)
            band_flush();
    }
}

/* ---------------- the loop ---------------- */

#define ZX_REG_COUNT     0x80u     /* fujimail's register numbers               */

/* A store to the register page is a whole register write, expanded into the
 * REGSEL/REGDATA pair fujimail decodes; a store to the TX page appends. */
static void mailbox_write(uint16_t offset, uint8_t data)
{
    unsigned page = offset & FN_H_PAGE_MASK;
    unsigned low = offset & 0xFF;

    if (page == FN_H_REGSEL || page == FN_H_REGDATA) {
        if (low >= ZX_REG_COUNT)
            return;
        fujimail_read_hotspot((uint16_t)(FN_H_REGSEL + low));
        fujimail_read_hotspot((uint16_t)(FN_H_REGDATA + data));
    } else if (page == FN_H_DATA) {
        fujimail_read_hotspot((uint16_t)(FN_H_DATA + data));
    }
}

static bool next_event(zx_event_t *event)
{
    uint16_t tail = zx_ring.tail;

    if (tail == zx_ring.head)
        return false;
    event->offset = zx_ring.buf[tail].offset;
    event->page = zx_ring.buf[tail].page;
    event->data = zx_ring.buf[tail].data;
    event->kind = zx_ring.buf[tail].kind;
    zx_ring.tail = (uint16_t)((tail + 1u) & (ZX_RING_LEN - 1u));
    return true;
}

void zx_service(void)
{
    zx_event_t event;

    while (next_event(&event)) {
        switch (event.kind) {
        case ZX_EV_MAILBOX:
            mailbox_write(event.offset, event.data);
            break;
        case ZX_EV_PRINTER:
            print_byte(event.data);
            break;
        case ZX_EV_ZXROW:
            take_zx_rows();
            break;
        case ZX_EV_ZXSTOP:
            take_zx_rows();
            band_flush();
            band_job = false;
            print_flush();
            break;
        case ZX_EV_FLASH:
            zx_snflash_write((uint32_t)event.page * ZX_SLOT_SIZE + event.offset, event.data);
            sn_write_ms = plat->now_ms();
            break;
        case ZX_EV_W5100:
            zx_w5100_write(event.offset, event.data);
            break;
        case ZX_EV_SN_SEND:
            zx_w5100_send(event.offset);
            break;
        case ZX_EV_SN_CONTROL:
            if (!(event.data & ZX_SN_CTL_W5100_RUN))
                zx_w5100_reset();
            break;
        default:
            break;
        }
    }
    if (print_len && plat->now_ms() - print_last_ms >= ZX_PRINT_IDLE_MS)
        print_flush();
    if (zx_bus.mode == ZX_MODE_SPECTRANET) {
        zx_w5100_service();
        if (zx_snflash_changed())
            sn_unsaved = true;
        if (sn_unsaved && plat->now_ms() - sn_write_ms >= ZX_SN_SAVE_MS)
            save_sn_flash();
    }
    zx_poke(FN_R_LINK, plat->link_up() ? 1 : 0);
    zx_poke(FN_R_PORT7FFD, zx_bus.port7ffd);
    zx_poke(FN_R_PORT1FFD, zx_bus.port1ffd);
    zx_poke(FN_R_BORDER, zx_bus.border);
    zx_bus.link_up = plat->link_up();
    if (resetting && (int32_t)(plat->now_ms() - reset_until) >= 0) {
        resetting = false;
        plat->pull_reset(false);
    }
    check_fingerprint();
}

void zx_repaint(void)
{
    zx_poke(FN_R_MODEL, zx_bus.model);
    zx_poke(FN_R_MODE, zx_bus.mode);
    zx_poke(FN_R_KIND, staged ? ZX_KIND_CARTRIDGE : ZX_KIND_NONE);
    zx_poke(FN_R_SETTINGS, live_settings());
    zx_poke(FN_R_FORCED, forced_off);
}

void zx_poke(unsigned offset, uint8_t value)
{
    if (offset < FN_R_PAINT_END)
        zx_arena[offset] = value;
}

void zx_service_init(const zx_platform_t *platform, const uint8_t *rom, unsigned rom_len,
                     const uint8_t *config, unsigned config_len, const uint8_t *spectranet,
                     uint8_t saved, uint8_t forced, bool plus3)
{
    plat = platform;
    rom_image = rom;
    rom_size = rom_len;
    config_image = config;
    config_size = config_len;
    sn_image = spectranet;
    sn_unsaved = false;
    button_down = button_long = false;
    settings = saved;
    forced_off = forced;
    plus3_dip = plus3;

    memset(&zx_ring, 0, sizeof(zx_ring));
    memset(zx_arena, 0, sizeof(zx_arena));
    memset(&zx_bus, 0, sizeof(zx_bus));
    staged = NULL;
    zx_w5100_init(plat->transact, plat->now_ms);
    map_pages();
    map_traps();
    zx_bus.page_rd = page_rd;
    zx_bus.page_wr = page_wr;
    zx_bus.trap_map = trap_map;
    zx_bus.joystick = 0;
    apply_settings();
    zx_set_model(ZX_MODEL_UNKNOWN);
    to_native(false);
    zx_bus_reset(&zx_bus);
}
