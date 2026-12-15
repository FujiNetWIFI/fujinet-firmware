/* test_service.c -- zx_service.c with a fake platform: the fingerprint and the restart
 * into CONFIG, the cartridge and the card commands, settings, the printers and the button. */

#include "check.h"
#include "zx_fake.h"

static void advance(uint32_t msec)
{
    fake_ms += msec;
    zx_service();
}

static void test_fingerprint_restarts_into_config(void)
{
    static const uint8_t rom_plus3[] = {0xF3, 0x01, 0x03, 0x6C};

    fake_init(ZX_MODEL_UNKNOWN);
    fake_spectrum_reset();
    CHECK(!zx_bus.reset_paged);
    for (unsigned addr = 0; addr < 4; addr++)
        fake_read((uint16_t)addr, false, rom_plus3[addr]);
    advance(0);
    CHECK_EQ(zx_bus.model, ZX_MODEL_PLUS3);
    CHECK_EQ(zx_arena[FN_R_MODEL], ZX_MODEL_PLUS3);
    CHECK(zx_bus.rom2oe_on);
    CHECK_EQ(fake_resets, 1);
    CHECK(fake_reset_low);
    CHECK(zx_bus.reset_paged);
    advance(ZX_RESET_MS - 1);
    CHECK(fake_reset_low);
    advance(1);
    CHECK(!fake_reset_low);
    fake_spectrum_reset();
    CHECK(zx_bus.paged);

    /* a ROM it doesn't know is a 48K's, unless the boot wrote 1FFD */
    fake_init(ZX_MODEL_UNKNOWN);
    fake_spectrum_reset();
    for (unsigned addr = 0; addr < 4; addr++)
        fake_read((uint16_t)addr, false, 0x00);
    advance(0);
    CHECK_EQ(zx_bus.model, ZX_MODEL_48K);
    CHECK(!zx_bus.rom2oe_on);

    /* power lost: the next start fingerprints again */
    zx_power_lost();
    CHECK_EQ(zx_bus.model, ZX_MODEL_UNKNOWN);
    CHECK(!zx_bus.reset_paged);
}

static void card_command(uint8_t cmd, uint8_t arg0, uint8_t arg1, uint8_t seq)
{
    zx_own_register(FN_REG_CARD_ARG, arg0);
    zx_own_register(FN_REG_CARD_ARG + 1, arg1);
    zx_own_register(FN_REG_CARD_CMD, cmd);
    zx_own_register(FN_REG_CARD_SEQ, seq);
}

static uint8_t cartridge[ZX_STAGE_SIZE];

static void stage_cartridge(void)
{
    for (unsigned idx = 0; idx < sizeof(cartridge); idx++)
        cartridge[idx] = (uint8_t)(idx * 3);
    zx_stage_image(cartridge, sizeof(cartridge));
}

/* Power lost: the card lets go of the Spectrum and forgets the machine and its image. */
static void test_power_lost(void)
{
    fake_init(ZX_MODEL_48K);
    zx_bus.reset_paged = true;
    fake_spectrum_reset();
    zx_bus.nmi_pending = true;
    stage_cartridge();
    CHECK_EQ(zx_arena[FN_R_KIND], ZX_KIND_CARTRIDGE);
    zx_power_lost();
    CHECK(!zx_bus.paged);
    CHECK(!zx_bus.nmi_pending);
    CHECK_EQ(zx_bus.model, ZX_MODEL_UNKNOWN);
    CHECK_EQ(zx_arena[FN_R_KIND], ZX_KIND_NONE);
    zx_set_model(ZX_MODEL_48K);
    card_command(ZX_CMD_RESET, ZX_RESET_STAGED, 0, 3);
    CHECK_EQ(zx_arena[FN_R_CMD_ERR], ZX_CERR_NOIMAGE);
}

static void test_cartridge_boot(void)
{
    fake_init(ZX_MODEL_48K);
    card_command(ZX_CMD_RESET, ZX_RESET_STAGED, 0, 7);
    CHECK_EQ(zx_arena[FN_R_CMD_SEQ], 7);
    CHECK_EQ(zx_arena[FN_R_CMD_ERR], ZX_CERR_NOIMAGE);
    CHECK_EQ(fake_resets, 0);

    stage_cartridge();
    CHECK_EQ(zx_arena[FN_R_KIND], ZX_KIND_CARTRIDGE);
    card_command(ZX_CMD_RESET, ZX_RESET_STAGED, 0, 8);
    CHECK_EQ(zx_arena[FN_R_CMD_ERR], ZX_CERR_OK);
    CHECK_EQ(fake_resets, 1);
    CHECK_EQ(zx_bus.mode, ZX_MODE_CARTRIDGE);
    advance(ZX_RESET_MS);
    fake_spectrum_reset();
    CHECK_EQ(fake_read(0x0000, true, 0xF3), 0x00);
    CHECK_EQ(fake_read(0x3FFF, false, 0), (uint8_t)(0x3FFF * 3));

    /* back to the Spectrum's own ROM */
    card_command(ZX_CMD_RESET, ZX_RESET_BASIC, 0, 9);
    CHECK_EQ(zx_bus.mode, ZX_MODE_NATIVE);
    advance(ZX_RESET_MS);
    fake_spectrum_reset();
    CHECK(!zx_bus.paged);

    /* anything but 16K is no cartridge */
    zx_stage_image(cartridge, sizeof(cartridge) - 1);
    CHECK_EQ(zx_arena[FN_R_KIND], ZX_KIND_NONE);
    card_command(ZX_CMD_RESET, ZX_RESET_STAGED, 0, 10);
    CHECK_EQ(zx_arena[FN_R_CMD_ERR], ZX_CERR_NOIMAGE);
    card_command(99, 0, 0, 11);
    CHECK_EQ(zx_arena[FN_R_CMD_ERR], ZX_CERR_BADCMD);
}

static void test_settings(void)
{
    fake_init(ZX_MODEL_48K);
    CHECK(zx_bus.rst8_on && zx_bus.zxprinter_on && zx_bus.kempston_on);
    card_command(ZX_CMD_SETTINGS, 0, ZX_SET_KEMPSTON | ZX_SET_RST8, 1);
    CHECK_EQ(fake_saved, ZX_SET_ZXPRINTER);
    CHECK(!zx_bus.kempston_on && !zx_bus.rst8_on && zx_bus.zxprinter_on);
    CHECK_EQ(zx_arena[FN_R_SETTINGS], ZX_SET_ZXPRINTER);
    card_command(ZX_CMD_SETTINGS, ZX_SET_KEMPSTON, 0, 2);
    CHECK(zx_bus.kempston_on);

    /* a DIP's force-off wins over what is saved */
    zx_service_init(&fake_platform, fake_rom, sizeof(fake_rom), fake_config,
                    sizeof(fake_config), fake_sn, ZX_SET_DEFAULT, ZX_SET_KEMPSTON, false);
    CHECK(!zx_bus.kempston_on);
    CHECK_EQ(zx_arena[FN_R_FORCED], ZX_SET_KEMPSTON);
}

static void test_text_printer(void)
{
    fake_init(ZX_MODEL_48K);
    zx_note(0, 0, 'H', ZX_EV_PRINTER);
    zx_note(0, 0, 'I', ZX_EV_PRINTER);
    advance(0);
    CHECK_EQ(fake_print_len, 0);
    advance(ZX_PRINT_IDLE_MS);
    CHECK_EQ(fake_print_len, 2);
    CHECK(memcmp(fake_printed, "HI", 2) == 0);
    zx_note(0, 0, 'X', ZX_EV_PRINTER);
    zx_note(0, 0, '\n', ZX_EV_PRINTER);
    advance(0);
    CHECK_EQ(fake_print_len, 4);
}

static void test_zx_printer_bands(void)
{
    fake_init(ZX_MODEL_48K);
    fake_spectrum_reset();
    /* nine rows: row r has dot r set, so one band and a ninth row left over */
    for (unsigned row = 0; row < 9; row++) {
        for (unsigned dot = 0; dot < 256; dot++) {
            int event;

            fake_in(0x00FB);
            event = zx_io_write(&zx_bus, 0x00FB, dot == row ? 0x80 : 0x00);
            if (event != ZX_EV_NONE)
                zx_note(0, 0, 0, (uint8_t)event);
        }
    }
    /* ESC 3 24, ESC K 0 1, 256 columns, CR LF: past one batch, then the newline ends it */
    advance(0);
    CHECK_EQ(fake_print_len, 3 + 4 + 256 + 2);
    CHECK(memcmp(fake_printed, "\x1B" "3" "\x18" "\x1B" "K" "\x00" "\x01", 7) == 0);
    for (unsigned col = 0; col < 8; col++)
        CHECK_EQ(fake_printed[7 + col], 0x80 >> col);
    CHECK_EQ(fake_printed[7 + 8], 0x00);
    /* the motor stopping flushes the last row as its own band */
    zx_note(0, 0, 0, (uint8_t)zx_io_write(&zx_bus, 0x00FB, 0x04));
    advance(0);
    CHECK_EQ(fake_print_len, (3 + 4 + 256 + 2) + (4 + 256 + 2));
    CHECK_EQ(fake_printed[3 + 4 + 256 + 2 + 4 + 8], 0x80);  /* the ninth row's dot 8 */
}

static void test_mailbox_writes(void)
{
    fake_init(ZX_MODEL_48K);
    zx_note(FN_H_REGSEL + 0x10, ZX_PAGE_MAILBOX, 5, ZX_EV_MAILBOX);
    advance(0);
    CHECK_EQ(fake_hotspots, 2);                   /* REGSEL then REGDATA */
    CHECK_EQ(fake_hotspot_last, FN_H_REGDATA + 5);
    zx_note(FN_H_DATA + 0x33, ZX_PAGE_MAILBOX, 0xAB, ZX_EV_MAILBOX);
    advance(0);
    CHECK_EQ(fake_hotspot_last, FN_H_DATA + 0xAB);
}

/* Page A at page, then a write at offset in it, as SpectraNet's flashwrite pages them. */
static void flash_write(uint8_t page, uint16_t offset, uint8_t data)
{
    fake_out(0x003B, page);
    fake_write((uint16_t)(0x1000 + offset), data);
}

static void boot_spectranet(void)
{
    static const uint8_t rom48[] = {0xF3, 0xAF, 0x11, 0xFF};

    fake_spectrum_reset();
    for (unsigned addr = 0; addr < 4; addr++)
        fake_read((uint16_t)addr, false, rom48[addr]);
    advance(0);
    CHECK_EQ(zx_bus.mode, ZX_MODE_SPECTRANET);
    CHECK(fake_reset_low);
    advance(ZX_RESET_MS);
    fake_spectrum_reset();
    zx_reset_seen();
    CHECK(zx_bus.paged);
}

static void test_spectranet_mode(void)
{
    fake_init(ZX_MODEL_UNKNOWN);
    zx_service_init(&fake_platform, fake_rom, sizeof(fake_rom), fake_config,
                    sizeof(fake_config), fake_sn, ZX_SET_DEFAULT | ZX_SET_SPECTRANET, 0,
                    false);
    boot_spectranet();
    CHECK_EQ(zx_arena[FN_R_MODE], ZX_MODE_SPECTRANET);
    CHECK_EQ(fake_read(0x0000, true, 0), 0x80);
    fake_out(0x003B, 0x1F);
    CHECK_EQ(fake_read(0x1123, false, 0), 0x9F);

    /* the W5100 at page B */
    fake_out(0x013B, 0x40);
    CHECK_EQ(fake_read(0x201A, false, 0), 0x55);
    fake_write(0x2400, 0x01);
    fake_write(0x2401, 0x01);
    advance(0);
    CHECK_EQ(fake_read(0x2403, false, 0), 0x13);
    fake_out(0x033B, 0x00);                   /* its reset, through the control port */
    advance(0);
    CHECK_EQ(fake_read(0x2403, false, 0), 0x00);

    /* the flash takes its commands, not plain writes, and is saved when they stop */
    flash_write(0x1F, 0x124, 0x00);
    advance(0);
    CHECK_EQ(fake_read(0x1124, false, 0), 0x9F);
    flash_write(5, 0x555, 0xAA);
    flash_write(2, 0xAAA, 0x55);
    flash_write(5, 0x555, 0xA0);
    flash_write(0x1F, 0x123, 0x00);
    advance(0);
    CHECK_EQ(fake_read(0x1123, false, 0), 0x00);
    CHECK_EQ(fake_sn_saves, 0);
    advance(ZX_SN_SAVE_MS);
    CHECK_EQ(fake_sn_saves, 1);
    CHECK_EQ(fake_sn_saved[0x1F123], 0x00);
    CHECK_EQ(fake_sn[0x1F123], 0x9F);

    /* the next power-on starts from the saved flash */
    zx_power_lost();
    boot_spectranet();
    fake_out(0x003B, 0x1F);
    CHECK_EQ(fake_read(0x1123, false, 0), 0x00);

    /* a long press leaves it for FujiNet's CONFIG */
    CHECK(zx_button(true));
    CHECK(zx_bus.nmi_pending);
    fake_ms += ZX_LONG_PRESS_MS - 1;
    CHECK(!zx_button(true));
    CHECK_EQ(zx_bus.mode, ZX_MODE_SPECTRANET);
    fake_ms += 1;
    zx_button(true);
    CHECK_EQ(zx_bus.mode, ZX_MODE_NATIVE);
    CHECK(fake_reset_low);
    zx_button(false);
    advance(ZX_RESET_MS);
    fake_spectrum_reset();
    CHECK(zx_bus.paged);
    CHECK_EQ(fake_read(0x0001, true, 0), 0x01);

    /* a cartridge booted from SpectraNet mode leaves it, its flash saved, first */
    zx_power_lost();
    boot_spectranet();
    flash_write(5, 0x555, 0xAA);
    flash_write(2, 0xAAA, 0x55);
    flash_write(5, 0x555, 0xA0);
    flash_write(0x1F, 0x125, 0x00);
    advance(0);
    stage_cartridge();
    card_command(ZX_CMD_RESET, ZX_RESET_STAGED, 0, 4);
    CHECK_EQ(zx_arena[FN_R_CMD_ERR], ZX_CERR_OK);
    CHECK_EQ(zx_bus.mode, ZX_MODE_CARTRIDGE);
    CHECK_EQ(fake_sn_saved[0x1F125], 0x00);
    advance(ZX_RESET_MS);
    fake_spectrum_reset();
    CHECK_EQ(fake_read(0x0001, true, 0), 3);
}

static void test_nmi_button(void)
{
    fake_init(ZX_MODEL_48K);
    fake_spectrum_reset();
    fake_out(ZX_PORT_CONTROL, ZX_CTL_PAGED);

    /* CONFIG or our ROM is running: no NMI */
    CHECK(!zx_button(true));
    CHECK(!zx_bus.nmi_pending);
    zx_button(false);

    /* a program is: the NMI, held until the menu is done with it */
    fake_out(ZX_PORT_CONTROL, 0);
    CHECK(!zx_bus.paged);
    CHECK(zx_button(true));
    CHECK(zx_bus.nmi_pending);
    zx_button(false);
    CHECK_EQ(fake_read(ZX_TRAP_NMI, true, 0), 0x06);
    CHECK(zx_bus.paged);
    CHECK(!zx_button(true));
    CHECK(zx_bus.nmi_pending);
    zx_button(false);
    fake_out(ZX_PORT_CONTROL, ZX_CTL_PAGED | ZX_CTL_NMI_DONE);
    CHECK(!zx_bus.nmi_pending);
}

int main(void)
{
    test_fingerprint_restarts_into_config();
    test_power_lost();
    test_cartridge_boot();
    test_settings();
    test_text_printer();
    test_zx_printer_bands();
    test_mailbox_writes();
    test_spectranet_mode();
    test_nmi_button();
    return check_done("test_service");
}
