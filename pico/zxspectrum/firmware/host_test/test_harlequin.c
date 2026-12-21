/* test_harlequin.c -- zx_card.h built with Harlequin-FN's pieces (boards/fujizx_harlequin/
 * zx_board.h): Don Superfo's paging decode (U4: A0 and A12 not decoded, the lock), his AY
 * decode (U56 / U51), the ROM set's banks, the AY's registers as core1 keeps them, and the
 * card-off DIP. */

#include "check.h"
#include "zx_fake.h"

zx_ay_ring_t zx_ay_ring;
zx_hq_t zx_hq;

/* A 64K set whose every byte says its bank and the low bits of its address. */
static uint8_t fake_set[4 * ZX_HQ_ROM_BANK];

static void hq_init(uint8_t model)
{
    for (unsigned idx = 0; idx < sizeof(fake_set); idx++)
        fake_set[idx] = (uint8_t)(((idx / ZX_HQ_ROM_BANK) << 6) | (idx & 0x3F));
    fake_init(model);
    memset(&zx_hq, 0, sizeof(zx_hq));
    zx_hq.sysrom = fake_set;
    zx_hq.ay_on = true;
    zx_bus.reset_paged = false;
    fake_spectrum_reset();
}

static int rom_byte(uint16_t addr)
{
    const uint8_t *ptr = zx_hq_rom_ptr(addr);

    return ptr ? *ptr : -1;
}

static int rom_bank(void)
{
    return rom_byte(0x1000) >> 6;
}

static void test_banks(void)
{
    hq_init(ZX_MODEL_PLUS3);
    CHECK(!zx_bus.paged);
    CHECK_EQ(fake_read(0x0000, true, 0xF3), -1);  /* window out: zx_board_rp.h adds the set */
    CHECK_EQ(rom_bank(), 0);
    CHECK_EQ(rom_byte(0x0005), 0x05);
    CHECK_EQ(rom_byte(0x4000), -1);           /* RAM: never the set's */
    fake_out(0x7FFD, 0x10);                   /* ROM0 */
    CHECK_EQ(rom_bank(), 1);
    fake_out(0x1FFD, 0x04);                   /* R1 */
    CHECK_EQ(rom_bank(), 3);
    CHECK(zx_bus.basic48);                    /* +3 set: ROM 3 is 48 BASIC */
    fake_out(0x7FFD, 0x00);
    CHECK_EQ(rom_bank(), 2);
    CHECK(!zx_bus.basic48);
}

static void test_paging_decode(void)
{
    hq_init(ZX_MODEL_128K);
    fake_out(0x5FFD, 0x10);                   /* A13 not decoded for 7FFD */
    CHECK_EQ(rom_bank(), 1);
    fake_out(0x0FFD, 0x04);                   /* A12 not decoded for 1FFD */
    CHECK_EQ(rom_bank(), 3);
    fake_out(0x3FFD, 0x00);                   /* A13 high, A14 low: the disk port */
    CHECK_EQ(rom_bank(), 3);
    fake_out(0x7FFC, 0x00);                   /* an even port: A0 not decoded */
    CHECK_EQ(rom_bank(), 2);
    CHECK_EQ(zx_bus.border, 0);
    fake_out(0x7FFF, 0x10);                   /* A1 high: not a latch */
    CHECK_EQ(rom_bank(), 2);
    fake_out(0x1FFD, 0x01);                   /* special paging: no ROM */
    CHECK(zx_bus.all_ram);
    CHECK(!zx_bus.basic48);
    fake_out(0x1FFD, 0x00);
    fake_out(0x7FFD, 0x30);                   /* ROM0 and the lock */
    CHECK_EQ(rom_bank(), 1);
    fake_out(0x7FFD, 0x00);                   /* locked: both latches hold */
    fake_out(0x1FFD, 0x04);
    CHECK_EQ(rom_bank(), 1);
    fake_spectrum_reset();                    /* /RESET clears them */
    CHECK_EQ(rom_bank(), 0);
    CHECK(!zx_bus.locked);
}

static void test_ay_ports(void)
{
    hq_init(ZX_MODEL_128K);
    fake_out(0xFFFD, 7);                      /* select the mixer */
    CHECK_EQ(zx_io_write(&zx_bus, 0xBFFD, 0x38), ZX_EV_BOARD);
    CHECK_EQ(zx_bus.note_offset, 7);
    CHECK_EQ(zx_hq.ay_regs[7], 0x38);
    CHECK_EQ(fake_in(0xFFFD), 0x38);
    CHECK_EQ(fake_in(0xFFFC), -1);            /* an even port: the ULA's to answer */
    fake_out(0xFFFC, 1);                      /* writes decode on even ports too */
    fake_out(0xBFFC, 0xFF);
    CHECK_EQ(zx_hq.ay_regs[1], 0x0F);        /* a coarse period keeps 4 bits */
    fake_out(0xFFFD, 8);
    fake_out(0x8001, 0xFF);                   /* any A15 high, A14 low, A1 low: data */
    CHECK_EQ(zx_hq.ay_regs[8], 0x1F);
    fake_out(0xFFFD, 14);                     /* port A: an input reads high */
    fake_out(0xBFFD, 0x5A);
    CHECK_EQ(fake_in(0xFFFD), 0xFF);
    fake_out(0xFFFD, 7);
    fake_out(0xBFFD, 0x40);                   /* port A out */
    fake_out(0xFFFD, 14);
    CHECK_EQ(fake_in(0xFFFD), 0x5A);
    fake_spectrum_reset();                    /* the AY's /RESET is the Z80's */
    CHECK_EQ(zx_hq.ay_regs[7], 0);
    CHECK_EQ(zx_hq.ay_select, 0);
    zx_hq.ay_on = false;                     /* an AY in U54 answers instead */
    CHECK_EQ(fake_in(0xFFFD), -1);
    CHECK_EQ(zx_io_write(&zx_bus, 0xBFFD, 0x12), ZX_EV_NONE);
}

static void test_card_off(void)
{
    hq_init(ZX_MODEL_48K);
    zx_hq.card_off = true;
    zx_bus.reset_paged = true;
    fake_spectrum_reset();
    CHECK(!zx_bus.paged);                     /* no FujiNet ROM at reset */
    CHECK_EQ(zx_trap_kind(&zx_bus, 0x3FF8), ZX_TRAP_NONE);
    CHECK_EQ(fake_in(ZX_PORT_CONTROL), -1);   /* the card's ports are gone */
    CHECK_EQ(rom_byte(0x0000), 0x00);         /* the ROM set and the AY stay */
    fake_out(0xFFFD, 9);
    fake_out(0xBFFD, 0x0C);
    CHECK_EQ(fake_in(0xFFFD), 0x0C);
}

int main(void)
{
    test_banks();
    test_paging_decode();
    test_ay_ports();
    test_card_off();
    return check_done("test_harlequin");
}
