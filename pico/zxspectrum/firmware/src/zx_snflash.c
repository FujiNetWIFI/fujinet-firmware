/* zx_snflash.c -- SpectraNet's Am29F010, the command sequences its flashwrite library sends:
 * AA to 5555h and 55 to 2AAAh, then A0 and a byte to program, 80 and AA 55 again then 30 at
 * a sector or 10 at 5555h to erase, 90 for the IDs, F0 to read again. A program can only
 * clear bits, as the chip's can. The IDs are patched into the image while they are asked
 * for, since core1 serves reads from it.
 */

#include "zx_snflash.h"

#include <string.h>

#define UNLOCK1_ADDR  0x5555u
#define UNLOCK2_ADDR  0x2AAAu
#define ADDR_MASK     0x7FFFu      /* the chip decodes A0-A14 for its commands */
#define MAKER_AMD     0x01u
#define DEVICE_29F010 0x20u        /* SpectraNet erases a 16K sector for it */

/* The bytes of a command sequence. */
enum flash_byte {
    FLASH_UNLOCK1 = 0xAA,
    FLASH_UNLOCK2 = 0x55,
    FLASH_PROGRAM = 0xA0,
    FLASH_ERASE = 0x80,
    FLASH_IDS = 0x90,
    FLASH_RESET = 0xF0,
    FLASH_ERASE_SECTOR = 0x30,
    FLASH_ERASE_CHIP = 0x10,
};

enum flash_step {
    STEP_READ,                      /* reading the array */
    STEP_UNLOCK1,                   /* AA seen */
    STEP_UNLOCK2,                   /* AA 55 seen: a command next */
    STEP_PROGRAM,                   /* A0: the next write programs */
    STEP_ERASE1,                    /* 80: AA next */
    STEP_ERASE2,                    /* 80 AA: 55 next */
    STEP_ERASE3,                    /* 80 AA 55: 30 at a sector, or 10 at 5555h */
};

static uint8_t *flash;
static enum flash_step step;
static bool changed, ids_shown;
static uint8_t under_ids[2];

void zx_snflash_init(uint8_t *image)
{
    flash = image;
    step = STEP_READ;
    changed = false;
    ids_shown = false;
}

bool zx_snflash_changed(void)
{
    bool was = changed;

    changed = false;
    return was;
}

static void show_ids(bool show)
{
    if (show == ids_shown)
        return;
    if (show) {
        memcpy(under_ids, flash, sizeof(under_ids));
        flash[0] = MAKER_AMD;
        flash[1] = DEVICE_29F010;
    } else {
        memcpy(flash, under_ids, sizeof(under_ids));
    }
    ids_shown = show;
}

static void erase(uint32_t start, uint32_t length)
{
    memset(flash + start, 0xFF, length);
    changed = true;
}

static void command(uint8_t data)
{
    if (data == FLASH_PROGRAM)
        step = STEP_PROGRAM;
    else if (data == FLASH_ERASE)
        step = STEP_ERASE1;
    else if (data == FLASH_IDS)
        show_ids(true);
}

void zx_snflash_write(uint32_t addr, uint8_t data)
{
    uint32_t command_addr = addr & ADDR_MASK;
    enum flash_step was = step;

    addr &= ZX_SN_FLASH_SIZE - 1;
    step = STEP_READ;
    if (data == FLASH_RESET && was != STEP_PROGRAM) {  /* reset, from anywhere but a program */
        show_ids(false);
        return;
    }
    switch (was) {
    case STEP_READ:
        if (command_addr == UNLOCK1_ADDR && data == FLASH_UNLOCK1)
            step = STEP_UNLOCK1;
        break;
    case STEP_UNLOCK1:
        if (command_addr == UNLOCK2_ADDR && data == FLASH_UNLOCK2)
            step = STEP_UNLOCK2;
        break;
    case STEP_UNLOCK2:
        if (command_addr == UNLOCK1_ADDR)
            command(data);
        break;
    case STEP_PROGRAM:
        flash[addr] &= data;
        changed = true;
        break;
    case STEP_ERASE1:
        if (command_addr == UNLOCK1_ADDR && data == FLASH_UNLOCK1)
            step = STEP_ERASE2;
        break;
    case STEP_ERASE2:
        if (command_addr == UNLOCK2_ADDR && data == FLASH_UNLOCK2)
            step = STEP_ERASE3;
        break;
    case STEP_ERASE3:
        if (data == FLASH_ERASE_SECTOR)
            erase(addr & ~(ZX_SN_SECTOR_SIZE - 1), ZX_SN_SECTOR_SIZE);
        else if (data == FLASH_ERASE_CHIP && command_addr == UNLOCK1_ADDR)
            erase(0, ZX_SN_FLASH_SIZE);
        break;
    }
}
