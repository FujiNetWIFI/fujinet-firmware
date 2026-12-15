/* test_flash.c -- zx_snflash.c: the Am29F010 command sequences SpectraNet's flashwrite
 * library sends, at the addresses its page B mapping gives them. */

#include <string.h>

#include "check.h"
#include "zx_snflash.h"

static uint8_t flash[ZX_SN_FLASH_SIZE];

/* page B holds page 5 for 0x2555 and page 2 for 0x2AAA, as flashwrite.asm pages them */
static void unlock(void)
{
    zx_snflash_write(5 * 0x1000 + 0x555, 0xAA);
    zx_snflash_write(2 * 0x1000 + 0xAAA, 0x55);
}

static void command(uint8_t cmd)
{
    unlock();
    zx_snflash_write(5 * 0x1000 + 0x555, cmd);
}

static void fill(void)
{
    for (unsigned idx = 0; idx < sizeof(flash); idx++)
        flash[idx] = (uint8_t)(idx * 7);
    zx_snflash_init(flash);
}

static void test_program(void)
{
    fill();
    flash[0x1F123] = 0xFF;
    command(0xA0);
    zx_snflash_write(0x1F123, 0x5A);
    CHECK_EQ(flash[0x1F123], 0x5A);
    CHECK(zx_snflash_changed());
    CHECK(!zx_snflash_changed());

    /* a program only clears bits */
    flash[0x100] = 0x0F;
    command(0xA0);
    zx_snflash_write(0x100, 0xF0);
    CHECK_EQ(flash[0x100], 0x00);
    CHECK(zx_snflash_changed());

    /* without the command, a write changes nothing */
    flash[0x200] = 0xFF;
    zx_snflash_write(0x200, 0x12);
    CHECK_EQ(flash[0x200], 0xFF);
    CHECK(!zx_snflash_changed());
}

static void test_bad_sequence(void)
{
    fill();
    flash[0x300] = 0xFF;
    zx_snflash_write(0x5555, 0xAA);
    zx_snflash_write(0x2AAA, 0x54);
    zx_snflash_write(0x5555, 0xA0);
    zx_snflash_write(0x300, 0x00);
    CHECK_EQ(flash[0x300], 0xFF);

    /* F0 cancels a sequence half sent */
    unlock();
    zx_snflash_write(0x0000, 0xF0);
    zx_snflash_write(0x5555, 0xA0);
    zx_snflash_write(0x300, 0x00);
    CHECK_EQ(flash[0x300], 0xFF);
}

static void test_erase(void)
{
    fill();
    command(0x80);
    unlock();
    zx_snflash_write(0x4123, 0x30);
    CHECK_EQ(flash[0x3FFF], (uint8_t)(0x3FFF * 7));
    CHECK_EQ(flash[0x4000], 0xFF);
    CHECK_EQ(flash[0x7FFF], 0xFF);
    CHECK_EQ(flash[0x8000], (uint8_t)(0x8000 * 7));
    CHECK(zx_snflash_changed());

    /* the last sector, where SpectraNet keeps its configuration */
    command(0x80);
    unlock();
    zx_snflash_write(0x1F000, 0x30);
    CHECK_EQ(flash[0x1C000], 0xFF);
    CHECK_EQ(flash[0x1BFFF], (uint8_t)(0x1BFFF * 7));

    command(0x80);
    unlock();
    zx_snflash_write(0x5555, 0x10);
    for (unsigned idx = 0; idx < sizeof(flash); idx += 0x1000)
        CHECK_EQ(flash[idx], 0xFF);
}

static void test_ids(void)
{
    fill();
    command(0x90);
    CHECK_EQ(flash[0], 0x01);
    CHECK_EQ(flash[1], 0x20);
    zx_snflash_write(0x0000, 0xF0);
    CHECK_EQ(flash[0], 0x00);
    CHECK_EQ(flash[1], 0x07);
    CHECK(!zx_snflash_changed());
}

int main(void)
{
    test_program();
    test_bad_sequence();
    test_erase();
    test_ids();
    return check_done("test_flash");
}
