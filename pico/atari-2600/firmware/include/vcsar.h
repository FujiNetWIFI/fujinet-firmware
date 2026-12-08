/* vcsar.h -- the Starpath Supercharger: 6K of RAM and a 2K BIOS behind two 2K slots, behaving
 * as Stella's CartAR does; test_ar.c checks it against a transcription. Static inline, like
 * vcsmap.h, so core1, the MAME device and the host tests run one implementation.
 *
 * The board has no R/W line either. A store is the low byte of an access to $x0xx, held, and
 * written by the fifth distinct access after it; $1FF8 sets the slots from the held byte. A
 * load, which the real board reads off tape, is asked for by arbios.asm's store to $1FF9 from
 * zero page, and copied from the pushed file while the BIOS waits in the console's RAM.
 */

#ifndef VCSAR_H
#define VCSAR_H

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

/* core1 runs these on every access, where a call's overhead is time it does not have. */
#if defined(__GNUC__)
#define VCSAR_INLINE static inline __attribute__((always_inline))
#else
#define VCSAR_INLINE static inline
#endif

#define VCSAR_LOAD_SIZE  8448u      /* 8K of pages, then a 256-byte header */
#define VCSAR_PAGES_AT   0u
#define VCSAR_HEADER_AT  8192u
#define VCSAR_BANK       2048u
#define VCSAR_RAM_SIZE   (3u * VCSAR_BANK)

/* Where arbios.asm reads a load's header back: its bank byte and start address. */
#define VCSAR_HANDOFF    0x7F0u

typedef struct {
    uint8_t ram[VCSAR_RAM_SIZE];
    uint8_t bios[VCSAR_BANK];

    /* The two slots, $1000-$17FF and $1800-$1FFF, for each of the eight layouts. */
    uint8_t *layout[8][2];
    uint8_t *slot[2];
    bool slot1_rom;                 /* the BIOS is in $1800-$1FFF, so it takes no store */
    bool write_on;

    uint8_t hold;                   /* the data hold register */
    uint8_t count;                  /* distinct accesses since `hold` was set; 6 is none */
    uint16_t last;                  /* the last access, for distinctness and the load request */

    const uint8_t *image;           /* the pushed file: whole loads */
    uint8_t load_of[256];           /* a load number's place in the file */
} vcsar_t;

/* $1FF8's byte: bits 4-2 pick the slots, bit 1 turns stores on. Bit 0 powers the BIOS, which
 * Stella doesn't model either. */
VCSAR_INLINE void vcsar_configure(vcsar_t *board, uint8_t byte)
{
    uint8_t *const *pick = board->layout[(byte >> 2) & 7u];

    board->slot[0] = pick[0];
    board->slot[1] = pick[1];
    board->slot1_rom = pick[1] == board->bios;
    board->write_on = (byte & 0x02u) != 0;
}

/* One access to $1000-$1FFF, already counted, and the byte the board answers it with. */
VCSAR_INLINE uint8_t vcsar_access(vcsar_t *board, uint16_t addr)
{
    uint32_t slot = (addr >> 11) & 1u, off = addr & 0x07FFu;

    if (!(addr & 0x0F00u) && (!board->write_on || board->count > 5u)) {
        board->hold = (uint8_t)addr;
        board->count = 0;
    } else if ((addr & 0x1FFFu) == 0x1FF8u) {
        board->count = 6;
        vcsar_configure(board, board->hold);
    } else if (board->write_on && board->count == 5u) {
        if (slot == 0u || !board->slot1_rom)
            board->slot[slot][off] = board->hold;
        board->count = 6;
    }
    return board->slot[(addr >> 11) & 1u][off];
}

/* Count an access, if it is a distinct one. Every access the CPU makes passes through here,
 * the console's own included. */
VCSAR_INLINE void vcsar_bus(vcsar_t *board, uint16_t addr)
{
    addr &= 0x1FFFu;
    if (addr != board->last && board->count < 6u)
        board->count++;
    board->last = addr;
}

/* Is this store arbios.asm's load request: $1FF9 from code in zero page, with the BIOS in? */
VCSAR_INLINE bool vcsar_is_request(const vcsar_t *board, uint16_t addr, uint16_t before)
{
    return (addr & 0x1FFFu) == 0x1FF9u && board->slot1_rom && before <= 0x00FFu;
}

/* Copy load `number` into RAM, as Stella's loadIntoRAM() does, and leave its bank byte and
 * start address where arbios.asm reads them. An unknown number is the file's first load. */
static inline void vcsar_load(vcsar_t *board, uint8_t number)
{
    const uint8_t *load = board->image + (uint32_t)board->load_of[number] * VCSAR_LOAD_SIZE;
    const uint8_t *header = load + VCSAR_HEADER_AT;
    uint32_t pages = header[3] < 24u ? header[3] : 24u, page;

    for (page = 0; page < pages; page++) {
        uint32_t where = header[16u + page];
        uint32_t bank = where & 3u;

        if (bank < 3u)
            memcpy(board->ram + bank * VCSAR_BANK + ((where >> 2) & 7u) * 256u,
                   load + VCSAR_PAGES_AT + page * 256u, 256u);
    }
    board->bios[VCSAR_HANDOFF] = header[2];
    board->bios[VCSAR_HANDOFF + 1u] = header[0];
    board->bios[VCSAR_HANDOFF + 2u] = header[1];
}

/* Everything before the first access, on core0. `loads` whole loads are at `image`; `bios` is
 * arbios.asm, assembled. */
static inline void vcsar_reset(vcsar_t *board, const uint8_t *image, uint32_t loads,
                               const uint8_t *bios)
{
    static const uint8_t slot0[8] = { 2, 0, 2, 0, 2, 1, 2, 1 };
    static const uint8_t slot1[8] = { 3, 3, 0, 2, 3, 3, 1, 2 };     /* 3 is the BIOS */
    uint32_t idx;

    memset(board, 0, sizeof *board);
    memcpy(board->bios, bios, sizeof board->bios);
    for (idx = 0; idx < 8; idx++) {
        board->layout[idx][0] = board->ram + slot0[idx] * VCSAR_BANK;
        board->layout[idx][1] = slot1[idx] == 3u ? board->bios : board->ram + slot1[idx] * VCSAR_BANK;
    }
    /* Backwards, so the first load carrying a number is the one it finds, as Stella's scan. */
    board->image = image;
    for (idx = loads; idx-- > 0;)
        board->load_of[image[idx * VCSAR_LOAD_SIZE + VCSAR_HEADER_AT + 5u]] = (uint8_t)idx;
    board->count = 6;
    board->last = 0xFFFFu;
    vcsar_configure(board, 0);
}

#endif /* VCSAR_H */
