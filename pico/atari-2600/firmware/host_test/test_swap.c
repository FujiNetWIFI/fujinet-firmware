/* test_swap.c -- the swap as the cart splits it: staged on core0 while a client is served,
 * committed on core1 inside the stub's seven cycles, finished on core0. Checked against the
 * one-shot vcs_set_image() it replaced, for every board and claim.
 */

#include <stdint.h>
#include <string.h>

#include "check.h"
#include "fuji_mailbox.h"
#include "vcs_cart.h"

/* The one-shot swap before the split, as the reference. */
static void ref_set_image(vcs_mem_t *mem, const uint8_t *img, uint32_t len)
{
    mem->image = img;
    mem->image_size = len;

    memset(mem->win, 0xFF, FN_WINDOW_SIZE);
    if (img && len >= FN_BANK_SIZE)
        memcpy(mem->win + FN_BANK_SIZE, img + (len - FN_BANK_SIZE), FN_BANK_SIZE);

    mem->mailbox = img && len >= FN_BANK_SIZE &&
                   memcmp(mem->win + (FN_R_CLAIM - FN_WINDOW_BASE),
                          FN_R_CLAIM_SIG, FN_R_CLAIM_LEN) == 0;
    mem->armed = false;
    mem->arm_step = 0;
    mem->swap_armed = false;
    mem->regsel_armed = false;
    vcs_set_bank(mem, 0);
    mem->win[FN_B_FLAGS - FN_WINDOW_BASE] = mem->mailbox ? 0x02 : 0x00;

    if (mem->mailbox) {
        vcsmap_init(&mem->map, VCSMAP_FUJI, img, len, false);
    } else {
        vcsmap_kind_t kind = mem->hint;
        bool superchip = mem->hint_sc;
        if (kind == VCSMAP_NONE) {
            kind = vcsmap_detect(img, len);
            superchip = vcsmap_has_superchip(img, len);
        }
        vcsmap_init(&mem->map, kind, img, len, superchip);
    }
    mem->hint = VCSMAP_NONE;
    mem->hint_sc = false;
}

static uint8_t client[3 * FN_BANK_SIZE];
static uint8_t game[VCS_IMAGE_MAX];
static vcs_mem_t mem;
static vcs_mem_t ref;
static vcs_mem_t live;          /* mem as the bus saw it before the stage */

static uint32_t seed = 2600;

static uint8_t rnd(void)
{
    seed = seed * 1103515245u + 12345u;
    return (uint8_t)(seed >> 16);
}

static void fill(uint8_t *img, uint32_t len, int claim, int superchip)
{
    uint32_t idx;

    for (idx = 0; idx < len; idx++)
        img[idx] = rnd();
    if (superchip) {
        /* As MAME spots one: every 4K bank opens with the same RAM window, and the reset
         * vector points past it. */
        for (idx = 0x1000; idx < len; idx += 0x1000)
            memcpy(img + idx, img, 0x100);
        img[0x0FFD] = 0xF1;
        CHECK(vcsmap_has_superchip(img, len));
    }
    if (claim)
        memcpy(img + len - FN_BANK_SIZE + (FN_R_CLAIM - FN_FIXED_BASE),
               FN_R_CLAIM_SIG, FN_R_CLAIM_LEN);
}

/* CONFIG mid-session: claimed, armed for the swap, its window painted and its bank moved. */
static void serve_client(void)
{
    uint8_t evx, evy;

    fill(client, sizeof client, 1, 0);
    memset(&mem, 0, sizeof mem);
    vcs_set_image(&mem, client, sizeof client);
    vcs_write(&mem, FN_H_REGSEL + FN_HOT_ARM1, FN_ARM_MAGIC1, &evx, &evy);
    vcs_write(&mem, FN_H_REGSEL + FN_HOT_ARM2, FN_ARM_MAGIC2, &evx, &evy);
    vcs_set_bank(&mem, 1);
    memset(mem.win + (FN_T_BASE - FN_WINDOW_BASE), 0x3C, FN_R_PAINT_END - FN_T_BASE);
    mem.swap_armed = true;
}

/* Every byte the console can read, without moving a hotspot. */
static int serves_same(const vcs_mem_t *one, const vcs_mem_t *two, uint16_t from, uint16_t upto)
{
    uint32_t addr;

    for (addr = from; addr < upto; addr++)
        if (vcs_read_ex(one, (uint16_t)addr, false) != vcs_read_ex(two, (uint16_t)addr, false))
            return 0;
    return 1;
}

static int same_map(const vcsmap_t *one, const vcsmap_t *two)
{
    return one->kind == two->kind && one->rom == two->rom && one->rom_size == two->rom_size
        && one->bank == two->bank && memcmp(one->slot, two->slot, sizeof one->slot) == 0
        && one->superchip == two->superchip && one->watch_low == two->watch_low
        && one->fe_trigger == two->fe_trigger
        && memcmp(one->ram, two->ram, sizeof one->ram) == 0;
}

static int same_state(const vcs_mem_t *one, const vcs_mem_t *two)
{
    return one->image == two->image && one->image_size == two->image_size
        && one->lowbank == two->lowbank && one->bank == two->bank
        && one->mailbox == two->mailbox && one->armed == two->armed
        && one->arm_step == two->arm_step && one->swap_armed == two->swap_armed
        && one->regsel_armed == two->regsel_armed
        && one->hint == two->hint && one->hint_sc == two->hint_sc
        && same_map(&one->map, &two->map);
}

static void swap_to(const char *what, const uint8_t *img, uint32_t len, const char *cfg)
{
    serve_client();
    if (cfg)
        vcs_set_cfg(&mem, cfg, (unsigned)strlen(cfg));
    ref = mem;
    ref_set_image(&ref, img, len);

    /* core0 stages while the client is still being served: nothing the bus reads may move. */
    live = mem;
    vcs_stage_image(&mem, img, len);
    if (!serves_same(&mem, &live, 0x1000, 0x2000) || mem.map.kind != VCSMAP_FUJI
        || mem.map.watch_low != live.map.watch_low || !mem.swap_armed) {
        fprintf(stderr, "%s: the stage disturbed the client being served\n", what);
        check_fails++;
    }

    /* The first fetches after the stub's store: the vector, the cold stub, bank 0. */
    vcs_commit_image(&mem);
    if (!same_state(&mem, &ref) || !serves_same(&mem, &ref, 0x1000, 0x1800)
        || !serves_same(&mem, &ref, 0x1F00, 0x2000)
        || mem.win[FN_B_FLAGS - FN_WINDOW_BASE] != ref.win[FN_B_FLAGS - FN_WINDOW_BASE]) {
        fprintf(stderr, "%s: the commit does not serve what the one-shot swap did\n", what);
        check_fails++;
    }

    vcs_finish_image(&mem);
    if (!same_state(&mem, &ref) || memcmp(mem.win, ref.win, sizeof mem.win) != 0
        || !serves_same(&mem, &ref, 0x1000, 0x2000)) {
        fprintf(stderr, "%s: the finished swap differs from the one-shot swap\n", what);
        check_fails++;
    }
}

static void test_boards(void)
{
    static const struct {
        const char *what;
        uint32_t len;
        int claim, superchip;
        const char *cfg;
    } cases[] = {
        { "2K",          2048,  0, 0, NULL },
        { "4K",          4096,  0, 0, NULL },
        { "8K F8",       8192,  0, 0, NULL },
        { "8K F8SC",     8192,  0, 1, NULL },
        { "8K E0",       8192,  0, 0, "E0\r\n" },
        { "8K UA",       8192,  0, 0, "UA" },
        { "8K FE",       8192,  0, 0, "fe" },
        { "8K F8SC cfg", 8192,  0, 0, "F8SC" },
        { "12K FA",      12288, 0, 0, NULL },
        { "16K F6SC",    16384, 0, 1, NULL },
        { "32K F4",      32768, 0, 0, NULL },
        { "2K CV",       2048,  0, 0, "CV" },
        { "4K client",   4096,  1, 0, NULL },
        { "16K client",  16384, 1, 0, NULL },
        { "32K client",  32768, 1, 0, "F4" },
    };
    unsigned idx;

    for (idx = 0; idx < sizeof cases / sizeof cases[0]; idx++) {
        fill(game, cases[idx].len, cases[idx].claim, cases[idx].superchip);
        swap_to(cases[idx].what, game, cases[idx].len, cases[idx].cfg);
    }
}

/* The hint rides with the image it came with, and is spent at the stage. */
static void test_hint_spent(void)
{
    fill(game, 8192, 0, 0);
    serve_client();
    vcs_set_cfg(&mem, "E0", 2);
    vcs_stage_image(&mem, game, 8192);
    CHECK_EQ(mem.hint, VCSMAP_NONE);
    vcs_set_cfg(&mem, "UA", 2);         /* a later .cfg cannot change the staged board */
    vcs_commit_image(&mem);
    CHECK_EQ(mem.map.kind, VCSMAP_E0);
    CHECK(!mem.map.watch_low);
}

int main(void)
{
    test_boards();
    test_hint_spent();
    return check_done("test_swap");
}
