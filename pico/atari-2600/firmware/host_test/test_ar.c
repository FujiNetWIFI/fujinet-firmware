/* test_ar.c -- vcsar.h, and the Supercharger in vcsmap.h, against a reference transcribed from
 * Stella's src/emucore/CartAR.cxx (handleHotspot(), bankConfiguration(), loadIntoRAM()) and the
 * distinct-access count its M6502 keeps, in Stella's shape so it can disagree with them:
 *
 *   Copyright (c) 1995-2026 by Bradford W. Mott, Stephen Anthony and the Stella Team.
 *   Stella is free software, under the GNU General Public License, version 2 or later.
 */

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "vcsmap.h"
#include "vcs_cart.h"

static int fails;

/* --------------------------------------------------------------------------
 * The reference.
 * -------------------------------------------------------------------------- */
enum { BANK_SIZE = 2048, RAM_SIZE = 3 * BANK_SIZE, LOAD_SIZE = 8448 };

typedef struct {
    uint8_t myImage[RAM_SIZE + BANK_SIZE];
    uint32_t myImageOffset[2];
    bool myWriteEnabled, myWritePending;
    uint8_t myDataHoldRegister;
    uint32_t myNumberOfDistinctAccesses;
    uint32_t distinctAccesses;          /* M6502::distinctAccesses() */
    uint16_t myLastAddress;             /* M6502's, for that count */
    const uint8_t *myLoadImages;
    uint32_t myNumberOfLoadImages;
    uint8_t myHeader[256];
} ref_t;

static void bankConfiguration(ref_t *ref, uint8_t configuration)
{
    static const uint32_t OFFSET_0[8] = {
        2 * BANK_SIZE, 0 * BANK_SIZE, 2 * BANK_SIZE, 0 * BANK_SIZE,
        2 * BANK_SIZE, 1 * BANK_SIZE, 2 * BANK_SIZE, 1 * BANK_SIZE
    };
    static const uint32_t OFFSET_1[8] = {
        3 * BANK_SIZE, 3 * BANK_SIZE, 0 * BANK_SIZE, 2 * BANK_SIZE,
        3 * BANK_SIZE, 3 * BANK_SIZE, 1 * BANK_SIZE, 2 * BANK_SIZE
    };
    const int bankConfig = (configuration & 0x1C) >> 2;

    ref->myWriteEnabled = configuration & 0x02;
    ref->myImageOffset[0] = OFFSET_0[bankConfig];
    ref->myImageOffset[1] = OFFSET_1[bankConfig];
}

static void handleHotspot(ref_t *ref, uint16_t addr)
{
    // Cancel any pending write if more than 5 distinct accesses have occurred
    if (ref->myWritePending &&
        (ref->distinctAccesses > ref->myNumberOfDistinctAccesses + 5))
    {
        ref->myWritePending = false;
    }

    // Is the data hold register being set?
    if (!(addr & 0x0F00) && (!ref->myWriteEnabled || !ref->myWritePending))
    {
        ref->myDataHoldRegister = (uint8_t)addr;
        ref->myNumberOfDistinctAccesses = ref->distinctAccesses;
        ref->myWritePending = true;
    }
    // Is the bank configuration hotspot being accessed?
    else if ((addr & 0x1FFF) == 0x1FF8)
    {
        ref->myWritePending = false;
        bankConfiguration(ref, ref->myDataHoldRegister);
    }
    // Commit write if exactly 5 distinct accesses have passed
    else if (ref->myWriteEnabled && ref->myWritePending &&
        (ref->distinctAccesses == (ref->myNumberOfDistinctAccesses + 5)))
    {
        if ((addr & 0x0800) == 0)
        {
            ref->myImage[(addr & 0x07FF) + ref->myImageOffset[0]] = ref->myDataHoldRegister;
        }
        else if (ref->myImageOffset[1] != (3 * BANK_SIZE))    // Can't poke to ROM :-)
        {
            ref->myImage[(addr & 0x07FF) + ref->myImageOffset[1]] = ref->myDataHoldRegister;
        }
        ref->myWritePending = false;
    }
}

/* Every access the CPU makes, as M6502::peek()/poke() count it, then the cart's peek. */
static int ref_access(ref_t *ref, uint16_t addr)
{
    if (addr != ref->myLastAddress) {
        ref->distinctAccesses++;
        ref->myLastAddress = addr;
    }
    if (!(addr & 0x1000))
        return -1;
    handleHotspot(ref, addr);
    return ref->myImage[(addr & 0x07FF) + ref->myImageOffset[(addr & 0x0800) ? 1 : 0]];
}

/* loadIntoRAM(), less its messages and its writes into the console's RAM. */
static void loadIntoRAM(ref_t *ref, uint8_t load)
{
    for (uint32_t image = 0; image < ref->myNumberOfLoadImages; ++image)
    {
        const uint8_t *image_off = ref->myLoadImages + image * LOAD_SIZE;

        if (image_off[8192 + 5] == load)
        {
            memcpy(ref->myHeader, image_off + 8192, 256);
            const size_t numPages = ref->myHeader[3] < RAM_SIZE / 256 ? ref->myHeader[3]
                                                                      : RAM_SIZE / 256;
            for (size_t loaded = 0; loaded < numPages; ++loaded)
            {
                const size_t bank = ref->myHeader[16 + loaded] & 0x03;
                const size_t page = (ref->myHeader[16 + loaded] & 0x1C) >> 2;

                if (bank < 3)
                    memcpy(ref->myImage + bank * BANK_SIZE + page * 256, image_off + loaded * 256, 256);
            }
            return;
        }
    }
}

/* Not Stella's: arbios.asm reads the load's bank byte and start address back from its ROM,
 * where the cart leaves them, instead of having them written into the console's RAM. */
static void ref_handoff(ref_t *ref)
{
    ref->myImage[RAM_SIZE + VCSAR_HANDOFF] = ref->myHeader[2];
    ref->myImage[RAM_SIZE + VCSAR_HANDOFF + 1] = ref->myHeader[0];
    ref->myImage[RAM_SIZE + VCSAR_HANDOFF + 2] = ref->myHeader[1];
}

static void ref_reset(ref_t *ref, const uint8_t *bios, const uint8_t *loads, uint32_t count)
{
    memset(ref, 0, sizeof *ref);
    memcpy(ref->myImage + RAM_SIZE, bios, BANK_SIZE);
    ref->myLoadImages = loads;
    ref->myNumberOfLoadImages = count;
    ref->myLastAddress = 0xFFFF;
    bankConfiguration(ref, 0);
}

/* -------------------------------------------------------------------------- */

static uint32_t seed = 2600;
static uint32_t next_rand(void)
{
    seed = seed * 1103515245u + 12345u;
    return seed >> 8;
}

static uint8_t loads[4 * LOAD_SIZE];
static uint8_t bios[BANK_SIZE];

/* Three loads numbered $00, $11 and $22, each mapping its pages anywhere, bank 3 (ROM) and
 * more than 24 pages included, as a corrupt header might. */
static void make_loads(void)
{
    static const uint8_t numbers[4] = { 0x00, 0x11, 0x22, 0x11 };   /* the last is a twin */
    uint32_t idx, pos;

    for (pos = 0; pos < sizeof loads; pos++)
        loads[pos] = (uint8_t)next_rand();
    for (idx = 0; idx < 4; idx++) {
        uint8_t *header = loads + idx * LOAD_SIZE + 8192;

        header[0] = (uint8_t)next_rand();
        header[1] = (uint8_t)(0xF0 | (next_rand() & 0x0F));
        header[2] = (uint8_t)next_rand();
        header[3] = (uint8_t)(idx == 2 ? 30 : 8 + next_rand() % 17);
        header[5] = numbers[idx];
    }
    for (pos = 0; pos < sizeof bios; pos++)
        bios[pos] = (uint8_t)next_rand();
}

static int same(const vcsar_t *board, const ref_t *ref)
{
    return memcmp(board->ram, ref->myImage, RAM_SIZE) == 0
        && board->slot[0] == board->ram + ref->myImageOffset[0]
        && (ref->myImageOffset[1] == 3 * BANK_SIZE ? board->slot1_rom && board->slot[1] == board->bios
                                                   : board->slot[1] == board->ram + ref->myImageOffset[1])
        && board->write_on == ref->myWriteEnabled;
}

/* An address that reaches the hold page, the bank hotspot and the slots often, and the
 * console's own space and repeats, which do not count, as well. */
static uint16_t pick_addr(uint16_t last)
{
    uint32_t roll = next_rand();

    switch (roll & 7u) {
    case 0:  return (uint16_t)(0x1000u | ((roll >> 8) & 0xFFu));           /* hold */
    case 1:  return 0x1FF8;
    case 2:  return (uint16_t)((roll >> 8) & 0x0FFFu);                     /* console */
    case 3:  return last;                                                   /* a repeat */
    default: return (uint16_t)(0x1000u | ((roll >> 8) & 0x0FFFu));
    }
}

/* vcsar.h's accesses against CartAR's, one at a time. */
static void test_accesses(unsigned steps)
{
    static vcsar_t board;
    ref_t ref;
    uint16_t addr = 0;
    unsigned step;

    make_loads();
    vcsar_reset(&board, loads, 4, bios);
    ref_reset(&ref, bios, loads, 4);

    for (step = 0; step < steps; step++) {
        addr = pick_addr(addr);
        vcsar_bus(&board, addr);
        int got = (addr & 0x1000) ? vcsar_access(&board, addr) : -1;
        int want = ref_access(&ref, addr);

        if (got != want || !same(&board, &ref)) {
            fprintf(stderr, "FAIL: step %u $%04X: got %d, Stella %d%s\n", step, addr, got, want,
                    same(&board, &ref) ? "" : "; the RAM or the slots diverged");
            fails++;
            return;
        }
        if (step % 50000u == 49999u) {
            uint8_t number = (uint8_t)(0x11 * (next_rand() % 3));

            vcsar_load(&board, number);
            loadIntoRAM(&ref, number);
            ref_handoff(&ref);
        }
    }
}

/* A load lands as loadIntoRAM()'s, its header where arbios.asm reads it, and an unknown number
 * takes the file's first load. */
static void test_loads(void)
{
    static vcsar_t board;
    ref_t ref;
    static const uint8_t numbers[] = { 0x00, 0x11, 0x22 };
    unsigned idx;

    make_loads();
    for (idx = 0; idx < 3; idx++) {
        const uint8_t *header = loads + (idx == 1 ? 1 : idx) * LOAD_SIZE + 8192;

        vcsar_reset(&board, loads, 4, bios);
        ref_reset(&ref, bios, loads, 4);
        vcsar_load(&board, numbers[idx]);
        loadIntoRAM(&ref, numbers[idx]);
        if (memcmp(board.ram, ref.myImage, RAM_SIZE) != 0
            || board.bios[VCSAR_HANDOFF] != header[2] || board.bios[VCSAR_HANDOFF + 1] != header[0]
            || board.bios[VCSAR_HANDOFF + 2] != header[1]) {
            fprintf(stderr, "FAIL: load $%02X differs from Stella's\n", numbers[idx]);
            fails++;
        }
    }
    vcsar_reset(&board, loads, 4, bios);
    ref_reset(&ref, bios, loads, 4);
    vcsar_load(&board, 0x99);
    loadIntoRAM(&ref, 0x00);
    if (memcmp(board.ram, ref.myImage, RAM_SIZE) != 0) {
        fprintf(stderr, "FAIL: an unknown load number didn't take the first load\n");
        fails++;
    }
}

/* Through vcsmap, as the MAME device drives it: arbios.asm's request is a store to $1FF9 right
 * after an access in zero page, with the BIOS in; anything else at $1FF9 is not. */
static void test_request(void)
{
    static vcsmap_t map;
    static uint8_t ram[VCSAR_RAM_SIZE];

    make_loads();
    vcsmap_init(&map, VCSMAP_AR, loads, 4 * LOAD_SIZE, false);
    (void)vcsmap_serve(&map, 0x00E2, 0x00, true);
    vcsmap_write(&map, 0x1FF9, 0x22, true);
    if (map.supercharger.bios[VCSAR_HANDOFF] != loads[2 * LOAD_SIZE + 8192 + 2]
        || map.supercharger.bios[VCSAR_HANDOFF + 1] != loads[2 * LOAD_SIZE + 8192]) {
        fprintf(stderr, "FAIL: the BIOS's request didn't load $22\n");
        fails++;
    }

    vcsmap_init(&map, VCSMAP_AR, loads, 4 * LOAD_SIZE, false);
    memcpy(ram, map.supercharger.ram, sizeof ram);
    (void)vcsmap_serve(&map, 0x1234, 0x00, true);       /* from the cart, not zero page */
    vcsmap_write(&map, 0x1FF9, 0x22, true);
    if (memcmp(ram, map.supercharger.ram, sizeof ram) != 0
        || memcmp(map.supercharger.bios, vcsar_bios, VCSAR_BANK) != 0) {
        fprintf(stderr, "FAIL: a store to $1FF9 from the cart's own code loaded\n");
        fails++;
    }

    vcsmap_init(&map, VCSMAP_AR, loads, 4 * LOAD_SIZE, false);
    vcsar_configure(&map.supercharger, 0x08);                      /* RAM bank 0 in $1800-$1FFF */
    memcpy(ram, map.supercharger.ram, sizeof ram);
    (void)vcsmap_serve(&map, 0x00E2, 0x00, true);
    vcsmap_write(&map, 0x1FF9, 0x22, true);
    if (memcmp(ram, map.supercharger.ram, sizeof ram) != 0
        || memcmp(map.supercharger.bios, vcsar_bios, VCSAR_BANK) != 0) {
        fprintf(stderr, "FAIL: a store to $1FF9 with the BIOS switched out loaded\n");
        fails++;
    }
}

/* What the console reads first: the BIOS in $1800-$1FFF, its reset vector at $F80A. */
static void test_power_on(void)
{
    static vcsmap_t map;

    make_loads();
    vcsmap_init(&map, VCSMAP_AR, loads, LOAD_SIZE, false);
    if (vcsmap_serve(&map, 0x1FFC, 0xFF, false) != vcsar_bios[0x7FC]
        || vcsar_bios[0x7FC] != 0x0A || vcsar_bios[0x7FD] != 0xF8
        || vcsmap_detect(loads, 3 * LOAD_SIZE) != VCSMAP_AR || vcs_gate(3 * LOAD_SIZE) != 0) {
        fprintf(stderr, "FAIL: the BIOS isn't what the console finds at power-on\n");
        fails++;
    }
}

/* Whole loads open, up to the 64K the cart holds; a name can't put AR on anything else. */
static void test_sizes(void)
{
    static vcs_mem_t mem;

    make_loads();
    if (vcs_gate(0) == 0 || vcs_gate(7 * LOAD_SIZE) != 0 || vcs_gate(8 * LOAD_SIZE) == 0) {
        fprintf(stderr, "FAIL: OPEN took the wrong Supercharger sizes\n");
        fails++;
    }
    vcs_set_cfg(&mem, "AR", 2);
    if (vcs_gate_image(&mem, loads, 8192) == 0) {
        fprintf(stderr, "FAIL: an 8K image named AR was served, short of a whole load\n");
        fails++;
    }
    vcs_set_cfg(&mem, "AR", 2);
    if (vcs_gate_image(&mem, loads, 2 * LOAD_SIZE) != 0) {
        fprintf(stderr, "FAIL: two loads named AR were refused\n");
        fails++;
    }
}

int main(void)
{
    const unsigned steps = 400000;

    test_accesses(steps);
    test_loads();
    test_request();
    test_power_on();
    test_sizes();

    if (fails) {
        printf("test_ar: %d failures\n", fails);
        return 1;
    }
    printf("test_ar: PASS (%u accesses against Stella's CartAR, its loads, arbios.asm's load "
           "request, the power-on BIOS, and its sizes)\n", steps);
    return 0;
}
