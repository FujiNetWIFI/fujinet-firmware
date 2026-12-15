/* test_bus.c -- zx_card.h: the window, the traps, the ports, the snoops and the ZX
 * Printer's framing, with the tables zx_service.c builds. */

#include "check.h"
#include "zx_fake.h"

static void test_reset_into_window(void)
{
    fake_init(ZX_MODEL_48K);
    zx_bus.reset_paged = true;
    fake_spectrum_reset();
    CHECK(zx_bus.paged);
    CHECK_EQ(fake_read(0x0000, true, 0xF3), 0x00);
    CHECK_EQ(fake_read(0x1005, false, 0), 0x15);
    CHECK_EQ(fake_read(0x2007, false, 0), 0x27);
    CHECK_EQ(fake_read(0x4000, false, 0), -1);    /* past the window */

    zx_bus.reset_paged = false;
    fake_spectrum_reset();
    CHECK(!zx_bus.paged);
    CHECK_EQ(fake_read(0x0000, true, 0xF3), -1);
}

static void test_exit_and_entry(void)
{
    fake_init(ZX_MODEL_48K);
    zx_bus.reset_paged = true;
    fake_spectrum_reset();
    /* the RET at 0x007C comes from the card, then the window leaves */
    CHECK_EQ(fake_read(0x007C, true, 0x00), 0x0C);
    CHECK(!zx_bus.paged);
    CHECK_EQ(fake_read(0x007D, true, 0x00), -1);
    /* a read of 0x007C that is no fetch doesn't leave */
    zx_bus.paged = true;
    CHECK_EQ(fake_read(0x007C, false, 0), 0x0C);
    CHECK(zx_bus.paged);
    /* a CALL to 0x3FF8-0x3FFF comes in */
    zx_bus.paged = false;
    CHECK_EQ(fake_read(0x3FFB, true, 0xAA), 0x00);  /* card RAM shows at 0x3000 */
    CHECK(zx_bus.paged);
}

/* An interrupt acknowledge starts like a fetch of PC but reads nothing: no trap is taken. */
static void test_interrupt_acknowledge(void)
{
    fake_init(ZX_MODEL_48K);
    zx_bus.reset_paged = true;
    fake_spectrum_reset();
    fake_inta(ZX_TRAP_EXIT);                      /* at the RET that leaves the window */
    CHECK(zx_bus.paged);
    CHECK_EQ(fake_read(0x0038, true, 0xE5), 0x08);  /* the card's own 0x0038 */
    CHECK(zx_bus.paged);

    zx_bus.paged = false;
    fake_inta(ZX_TRAP_RST8);                      /* at a trap that pages in */
    CHECK(!zx_bus.paged);
    CHECK_EQ(fake_read(0x0039, true, 0x2A), -1);
}

static void test_rst8_follows_rom(void)
{
    fake_init(ZX_MODEL_128K);
    fake_spectrum_reset();
    CHECK(!zx_bus.basic48);                       /* the 128 editor's ROM */
    CHECK_EQ(fake_read(0x0008, true, 0x2A), -1);
    zx_io_write(&zx_bus, 0x7FFD, 0x10);
    CHECK(zx_bus.basic48);
    CHECK_EQ(fake_read(0x0008, true, 0x2A), 0x08);
    CHECK(zx_bus.paged);

    /* with the setting off, the 48 BASIC ROM's RST 8 is left alone */
    fake_init(ZX_MODEL_48K);
    fake_spectrum_reset();
    zx_bus.rst8_on = false;
    CHECK_EQ(fake_read(0x0008, true, 0x2A), -1);
}

static void test_128k_paging(void)
{
    fake_init(ZX_MODEL_128K);
    fake_spectrum_reset();
    zx_io_write(&zx_bus, 0x7FFD, 0x13);           /* any A1-low, A15-low port is 7FFD */
    CHECK_EQ(zx_bus.port7ffd, 0x13);
    zx_io_write(&zx_bus, 0xFFFD, 0x07);           /* the AY's register select */
    CHECK_EQ(zx_bus.port7ffd, 0x13);
    zx_io_write(&zx_bus, 0x7FFD, 0x30);           /* locks */
    zx_io_write(&zx_bus, 0x7FFD, 0x00);
    CHECK_EQ(zx_bus.port7ffd, 0x30);
    CHECK(zx_bus.locked);
    fake_spectrum_reset();
    CHECK(!zx_bus.locked);
    CHECK_EQ(zx_bus.port7ffd, 0x00);
}

static void test_plus3_paging(void)
{
    fake_init(ZX_MODEL_PLUS3);
    zx_bus.reset_paged = false;
    fake_spectrum_reset();
    zx_io_write(&zx_bus, 0x7FFD, 0x10);
    CHECK(!zx_bus.basic48);                       /* ROM 1, the syntax checker */
    zx_io_write(&zx_bus, 0x1FFD, 0x04);
    CHECK(zx_bus.basic48);                        /* ROM 3 */
    CHECK_EQ(fake_read(0x0008, true, 0x2A), 0x08);
    zx_bus.paged = false;

    zx_io_write(&zx_bus, 0x1FFD, 0x01);           /* all RAM: off the bus entirely */
    CHECK(zx_bus.all_ram);
    zx_bus.paged = true;
    CHECK_EQ(fake_read(0x0000, true, 0x00), -1);
    CHECK_EQ(fake_read(0x3FF8, true, 0x00), -1);
    zx_io_write(&zx_bus, 0x1FFD, 0x04);
    CHECK(!zx_bus.all_ram);
    /* on a +3, 7FFD also needs A14 high */
    zx_io_write(&zx_bus, 0x3FFD, 0x07);
    CHECK_EQ(zx_bus.port7ffd, 0x10);
}

static void test_native_ports(void)
{
    fake_init(ZX_MODEL_48K);
    zx_bus.reset_paged = false;
    fake_spectrum_reset();
    CHECK_EQ(fake_in(ZX_PORT_CONTROL), ZX_STS_ID);
    zx_io_write(&zx_bus, ZX_PORT_CONTROL, ZX_CTL_PAGED);
    CHECK(zx_bus.paged);
    CHECK_EQ(fake_in(ZX_PORT_CONTROL), ZX_STS_ID | ZX_STS_PAGED);
    zx_io_write(&zx_bus, ZX_PORT_CONTROL, 0);
    CHECK_EQ(fake_read(0x3FF8, true, 0), 0x00);      /* a trap pages in */
    CHECK_EQ(fake_in(ZX_PORT_CONTROL), ZX_STS_ID | ZX_STS_PAGED);

    zx_io_write(&zx_bus, ZX_PORT_PAGE_B, ZX_PAGE_MAILBOX);
    zx_arena[FN_R_MAGIC0] = 'F';
    CHECK_EQ(fake_read(0x2000 + FN_R_MAGIC0, false, 0), 'F');
    CHECK_EQ(zx_mem_write(&zx_bus, 0x2000 + FN_R_ACKSEQ, 0x55), ZX_EV_NONE);
    CHECK_EQ(zx_arena[FN_R_ACKSEQ], 0);           /* painted pages are the card's */
    CHECK_EQ(zx_mem_write(&zx_bus, 0x2000 + FN_H_REGSEL + 0x10, 3), ZX_EV_MAILBOX);
    CHECK_EQ(zx_mem_write(&zx_bus, 0x2000 + FN_H_DATA, 9), ZX_EV_MAILBOX);

    zx_io_write(&zx_bus, ZX_PORT_PAGE_A, ZX_PAGE_RAM + 5);
    CHECK_EQ(zx_mem_write(&zx_bus, 0x1234, 0x77), ZX_EV_NONE);
    CHECK_EQ(fake_read(0x1234, false, 0), 0x77);
    CHECK_EQ(zx_mem_write(&zx_bus, 0x0123, 0x99), ZX_EV_NONE);  /* ROM: dropped */
    CHECK_EQ(fake_read(0x0123, false, 0), 0x03);
    CHECK_EQ(zx_io_write(&zx_bus, ZX_PORT_PRINTER, 'A'), ZX_EV_PRINTER);

    zx_io_write(&zx_bus, ZX_PORT_CONTROL, 0);
    CHECK(!zx_bus.paged);
}

static void test_zx_printer(void)
{
    fake_init(ZX_MODEL_48K);
    fake_spectrum_reset();
    CHECK_EQ(fake_in(0x00FB), ZX_ZXPRINTER_READ);
    CHECK_EQ(fake_in(0x7FFB), ZX_ZXPRINTER_READ);
    /* the motor OUT before a line follows an OUT, so it is no dot */
    zx_bus.prn_after_in = false;
    CHECK_EQ(zx_io_write(&zx_bus, 0x00FB, 0x00), ZX_EV_NONE);
    for (unsigned dot = 0; dot < 256; dot++) {
        int event;

        fake_in(0x00FB);
        event = zx_io_write(&zx_bus, 0x00FB, (dot % 3 == 0) ? 0x80 : 0x00);
        CHECK_EQ(event, dot == 255 ? ZX_EV_ZXROW : ZX_EV_NONE);
    }
    CHECK_EQ(zx_bus.prn_head, 1);
    CHECK_EQ(zx_bus.prn_rows[0][0], 0x92);        /* dots 0, 3, 6 */
    CHECK_EQ(zx_io_write(&zx_bus, 0x00FB, 0x04), ZX_EV_ZXSTOP);

    zx_bus.zxprinter_on = false;
    CHECK_EQ(fake_in(0x00FB), -1);
}

static void test_kempston(void)
{
    fake_init(ZX_MODEL_48K);
    fake_spectrum_reset();
    zx_bus.joystick = 0x11;
    CHECK_EQ(fake_in(0x001F), 0x11);
    CHECK_EQ(fake_in(0xFF1F), 0x11);
    CHECK_EQ(fake_in(0x00DF), -1);                /* A6, A7 high: a Kempston mouse's */
    CHECK_EQ(fake_in(0x00FE), -1);                /* the ULA's */
    zx_bus.kempston_on = false;
    CHECK_EQ(fake_in(0x001F), -1);
}

static void test_nmi(void)
{
    fake_init(ZX_MODEL_48K);
    fake_spectrum_reset();
    CHECK_EQ(fake_read(0x0066, true, 0xF5), -1);  /* not ours */
    zx_bus.nmi_pending = true;
    CHECK_EQ(fake_read(0x0066, true, 0xF5), 0x06);
    CHECK(zx_bus.paged);
    zx_read_done(&zx_bus, 0x0100, 0xED, true);    /* RETN */
    CHECK(zx_bus.nmi_pending);
    zx_read_done(&zx_bus, 0x0101, 0x45, true);
    CHECK(!zx_bus.nmi_pending);
}

static void test_fingerprint_capture(void)
{
    static const uint8_t rom128[] = {0xF3, 0x01, 0x2B, 0x69};

    fake_init(ZX_MODEL_UNKNOWN);
    fake_spectrum_reset();
    CHECK(!zx_bus.paged);
    for (unsigned addr = 0; addr < 4; addr++)
        fake_read((uint16_t)addr, addr == 0 || addr == 1, rom128[addr]);
    fake_read(0x0004, true, 0x0B);                /* past the fingerprint: ignored */
    CHECK_EQ(zx_bus.boot_count, 4);
    CHECK_EQ(memcmp(zx_bus.boot_bytes, rom128, 4), 0);
}

static void test_spectranet_ports(void)
{
    /* native mode leaves SpectraNet's ports alone, so its detection finds none */
    fake_init(ZX_MODEL_48K);
    fake_spectrum_reset();
    CHECK_EQ(fake_in(ZX_PORT_SN_CONTROL), -1);
    CHECK_EQ(fake_in(ZX_PORT_SN_TRAP), -1);

    zx_bus.mode = ZX_MODE_SPECTRANET;
    fake_spectrum_reset();
    CHECK(zx_bus.paged);                          /* the CPLD pages in at reset */
    zx_io_write(&zx_bus, 0x00FE, 0x05);           /* border 5 */
    CHECK_EQ(fake_in(ZX_PORT_SN_CONTROL) & 0x07, 5);
    CHECK_EQ(fake_in(ZX_PORT_SN_TRAP), ZX_SN_CPLD_VERSION);
    CHECK_EQ(fake_in(ZX_PORT_CONTROL), -1);       /* the native set is off */

    zx_io_write(&zx_bus, ZX_PORT_SN_PAGE_A, 0x02);
    CHECK_EQ(fake_read(0x1003, false, 0), 0x23);
    zx_io_write(&zx_bus, ZX_PORT_SN_PAGE_B, ZX_PAGE_RAM);
    CHECK_EQ(zx_mem_write(&zx_bus, 0x2010, 0x5A), ZX_EV_NONE);
    CHECK_EQ(fake_read(0x2010, false, 0), 0x5A);
    CHECK_EQ(zx_mem_write(&zx_bus, 0x0010, 0x5A), ZX_EV_FLASH);

    /* the programmable trap raises NMI; its 0x0066 then comes in */
    zx_io_write(&zx_bus, ZX_PORT_SN_TRAP, 0x34);
    zx_io_write(&zx_bus, ZX_PORT_SN_TRAP, 0x12);
    zx_io_write(&zx_bus, ZX_PORT_SN_CONTROL, ZX_SN_CTL_TRAP);
    CHECK_EQ(zx_bus.sn_trap_addr, 0x1234);
    zx_bus.paged = false;
    CHECK_EQ(fake_read(0x1234, true, 0x00), -1);
    CHECK(zx_bus.nmi_pending);
    CHECK_EQ(fake_read(0x0066, true, 0xF5), 0x06);

    /* a page-in by port pages out the same way */
    zx_bus.paged = false;
    zx_io_write(&zx_bus, ZX_PORT_SN_CONTROL, ZX_SN_CTL_PAGEIN);
    CHECK(zx_bus.paged);
    zx_io_write(&zx_bus, ZX_PORT_SN_CONTROL, 0);
    CHECK(!zx_bus.paged);
}

static void test_cartridge(void)
{
    fake_init(ZX_MODEL_48K);
    zx_bus.mode = ZX_MODE_CARTRIDGE;
    fake_spectrum_reset();
    CHECK(zx_bus.paged);
    CHECK_EQ(zx_bus.slot_page[0], ZX_PAGE_STAGE);
    CHECK_EQ(zx_bus.slot_page[3], ZX_PAGE_STAGE + 3);
    CHECK_EQ(fake_read(0x007C, true, 0), 0x00);   /* no traps: the window stays */
    CHECK(zx_bus.paged);
    CHECK_EQ(zx_mem_write(&zx_bus, 0x0100, 0x12), ZX_EV_NONE);
    CHECK_EQ(fake_read(0x0100, false, 0), 0x00);
    /* a FujiNet-aware cartridge pages the mailbox in */
    zx_io_write(&zx_bus, ZX_PORT_PAGE_B, ZX_PAGE_MAILBOX);
    CHECK_EQ(zx_mem_write(&zx_bus, 0x2000 + FN_H_DATA, 1), ZX_EV_MAILBOX);
}

int main(void)
{
    test_reset_into_window();
    test_exit_and_entry();
    test_interrupt_acknowledge();
    test_rst8_follows_rom();
    test_128k_paging();
    test_plus3_paging();
    test_native_ports();
    test_zx_printer();
    test_kempston();
    test_nmi();
    test_fingerprint_capture();
    test_spectranet_ports();
    test_cartridge();
    return check_done("test_bus");
}
