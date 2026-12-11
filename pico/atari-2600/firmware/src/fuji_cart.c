/* fuji_cart.c -- the served window, the image buffers, and the core1/core0 ring.
 *
 * See fuji_cart.h for the split.
 */

#include <string.h>

#include "pico/stdlib.h"
#include "pico/multicore.h"
#include "hardware/sync.h"

#include "fuji_cart.h"
#include "fuji_mailbox.h"
#include "fujimail.h"
#include "fuji_watchdog.h"
#include "vcs_cart.h"
#include "vcs_pins.h"
#include "vcs_k36.h"
#include "vcs_render.h"

/* core1 reads these on the bus path, so they must be in SRAM, like everything
 * else it touches; fujicart_checksram() fails the build otherwise. */
vcs_mem_t fuji_mem;
fuji_ring_t fuji_ring;

/* Word-aligned, so the swap copies its top page a word at a time. */
uint8_t fuji_image[2][FUJI_IMAGE_MAX] __attribute__((aligned(4)));
uint32_t fuji_image_len[2];
volatile uint8_t fuji_live_image;

volatile bool fuji_have_staged;
volatile uint32_t fuji_staged_len;
volatile bool fuji_swap_done;

/* The 36-column kernel: core1 serves the code through fuji_mem.k36, core0 owns the text. */
uint8_t fuji_k36_code[2 * FN_K36_NBANK][FN_BANK_SIZE];
static k36_t k36;

volatile bool fuji_render_req;
volatile bool fuji_blit_req;
volatile uint8_t fuji_blit_xform;

static const uint8_t *config_rom;
static uint32_t config_size;
static fuji_watchdog_t watchdog;

uint8_t *fuji_cart_stage_buffer(void)
{
    return fuji_image[fuji_live_image ^ 1u];
}

/* vcs_set_image decides for itself whether the mailbox comes up, by looking for the claim
 * where the image's fixed half puts it. */
static void serve_config(void)
{
    uint32_t len = config_size > FUJI_IMAGE_MAX ? FUJI_IMAGE_MAX : config_size;

    memset(&fuji_ring, 0, sizeof fuji_ring);
    memset(&fuji_mem, 0, sizeof fuji_mem);
    fuji_have_staged = false;
    fuji_swap_done = false;
    fuji_render_req = false;
    fuji_blit_req = false;
    memcpy(fuji_image[0], config_rom, len);
    fuji_image_len[0] = len;
    fuji_live_image = 0;
    vcs_set_image(&fuji_mem, fuji_image[0], len);
}

void fuji_cart_init(const uint8_t *config, uint32_t config_len)
{
    config_rom = config;
    config_size = config_len;
    serve_config();
    /* VSENSE low for 10 ms, so a brown-out flicker is not a power cycle */
    fuji_watchdog_init(&watchdog, -1, VSENSE_PIN, 10000);
}

/* The console has no reset line, so its power switch is the way back to CONFIG. The cart
 * may stay up on USB power; core1 waits for VSENSE again before it drives. */
void fuji_cart_service(void)
{
    if (!fuji_watchdog_gone(&watchdog))
        return;
    multicore_reset_core1();
    serve_config();
    fujimail_paint();
    multicore_launch_core1(vcs_core1_main);
}

/* fujimail pokes CONSOLE addresses, straight out of fuji_mailbox.h. */
void __not_in_flash_func(fuji_cart_poke)(unsigned offset, uint8_t value)
{
    if (offset >= FN_WINDOW_BASE && offset < FN_WINDOW_BASE + FN_WINDOW_SIZE)
        fuji_mem.win[offset - FN_WINDOW_BASE] = value;
}

/* core0: a push finished and its bytes are in the staging buffer. Everything about the image
 * is decided now, so the swap has only a few stores left to do. */
uint8_t fuji_cart_stage(uint32_t len)
{
    uint8_t next = fuji_live_image ^ 1u;

    /* A booted game's map is live, and a hybrid's: staging would rebuild it under core1. */
    if (fuji_mem.map.kind != VCSMAP_FUJI)
        return FN_BOOT_ERR_STOREBUSY;
    fuji_image_len[next] = len;
    fuji_staged_len = len;
    vcs_stage_image(&fuji_mem, fuji_image[next], len);
    __dmb();
    fuji_have_staged = true;
    return 0;
}

/* core1: the client armed the swap and stored to the hotspot. The stub's JMP ($1FFC) reads the
 * new vector seven cycles later, so core0 finishes the window afterwards. */
void __not_in_flash_func(fuji_cart_serve_staged)(void)
{
    if (!fuji_have_staged)
        return;

    __dmb();
    fuji_live_image ^= 1u;
    fuji_have_staged = false;
    vcs_commit_image(&fuji_mem);
    fuji_swap_done = true;
    /* A hybrid's board is not the client loop's to serve. */
    if (fuji_mem.mailbox && fuji_mem.map.kind != VCSMAP_FUJI)
        vcs_serve_hybrid();
}

/* core0: the part of the swap no early fetch reaches. A booted client then starts a fresh
 * session, as at power-on: the commit left its own zeros where the magic and ACKSEQ go. */
void fuji_cart_finish_swap(void)
{
    if (!fuji_swap_done)
        return;
    fuji_swap_done = false;
    vcs_finish_image(&fuji_mem);
    if (fuji_mem.mailbox)
        fujimail_paint();
}

/* FN_BLIT_K36. Turning it on again keeps the text, so a bank that enters over another's screen
 * (the action menu) finds it still there. */
static void k36_mode(bool enable)
{
    if (enable && !fuji_mem.k36) {
        k36_init(&k36, fuji_k36_code);
        __dmb();
        fuji_mem.k36 = &fuji_k36_code[0][0];
    } else if (!enable) {
        fuji_mem.k36 = NULL;
    }
}

/* core0: do the work core1 deferred. Called from the service loop. */
void fuji_cart_service_deferred(void)
{
    if (fuji_render_req) {
        fuji_render_req = false;
        if (fuji_mem.k36)
            k36_row(&k36, fuji_mem.trow, fuji_mem.tbuf, fuji_mem.tlen, fuji_mem.tattr);
        else
            vcs_render_row(fuji_mem.win, fuji_mem.trow, fuji_mem.tbuf,
                           fuji_mem.tlen);
        /* Published after the row is rendered, so a client polling it cannot race the
         * render. */
        fuji_mem.win[FN_B_TEXTGEN - FN_WINDOW_BASE] =
            (uint8_t)((fuji_mem.win[FN_B_TEXTGEN - FN_WINDOW_BASE] ^ 0x80)
                      | (fuji_mem.trow & 0x1F));
    }

    if (fuji_blit_req) {
        fuji_blit_req = false;
        if (fuji_blit_xform == FN_BLIT_K36) {
            /* Its frames enter through FN_HOT_BANK, which only a FUJI client has. */
            if (fuji_mem.map.kind == VCSMAP_FUJI)
                k36_mode((fuji_mem.blit_src & 0xFFu) != 0);
            if (fuji_mem.k36)
                k36_band(&k36, (uint8_t)(fuji_mem.blit_src >> 8), (uint8_t)fuji_mem.blit_dst,
                         fuji_mem.blit_cnt);
        } else if (fuji_mem.k36 && fuji_blit_xform >= FN_BLIT_TGRID
                   && fuji_blit_xform <= FN_BLIT_TVIEW)
            k36_grid_blit(&k36, fuji_blit_xform, fuji_mem.blit_src, fuji_mem.blit_dst,
                          fuji_mem.blit_cnt, fuji_mem.path[fuji_mem.path_sel],
                          fuji_mem.path_len[fuji_mem.path_sel]);
        else if (fuji_mem.k36 && fuji_blit_xform == FN_BLIT_TCELL)
            k36_cell(&k36, (uint8_t)(fuji_mem.blit_dst / FN_K36_COLS),
                     (uint8_t)(fuji_mem.blit_dst % FN_K36_COLS), (uint8_t)fuji_mem.blit_src);
        else if (fuji_mem.k36 && fuji_blit_xform == FN_BLIT_PATH)
            k36_path_row(&k36, fuji_mem.path[fuji_mem.path_sel],
                         fuji_mem.path_len[fuji_mem.path_sel], fuji_mem.blit_src,
                         (uint8_t)fuji_mem.blit_dst, fuji_mem.blit_cnt);
        else if (fuji_mem.k36 && fuji_blit_xform == FN_BLIT_K36BG)
            k36_bg(&k36, (uint8_t)fuji_mem.blit_dst, fuji_mem.blit_cnt);
        else if (fuji_mem.k36 && fuji_blit_xform == FN_BLIT_K36GLYPH)
            k36_glyphs(&k36, (uint8_t)fuji_mem.blit_dst,
                       vcs_image_at(&fuji_mem, (uint8_t)(fuji_mem.blit_dst >> 8),
                                    fuji_mem.blit_src,
                                    (uint16_t)(fuji_mem.blit_cnt * FN_K36_GLYPHLEN)),
                       fuji_mem.blit_cnt);
        else if (fuji_blit_xform == FN_BLIT_TCELL)
            vcs_render_cell(fuji_mem.win,
                            (uint8_t)(fuji_mem.blit_dst / FN_T_COLS),
                            (uint8_t)(fuji_mem.blit_dst % FN_T_COLS),
                            (uint8_t)fuji_mem.blit_src);
        else if (fuji_blit_xform == FN_BLIT_PATH)
            vcs_render_path_row(fuji_mem.win,
                                fuji_mem.path[fuji_mem.path_sel],
                                fuji_mem.path_len[fuji_mem.path_sel],
                                fuji_mem.blit_src,
                                (uint8_t)fuji_mem.blit_dst,
                                fuji_mem.blit_cnt);
        else if (fuji_blit_xform == FN_BLIT_PATHPOKE)
            vcs_render_path_poke(fuji_mem.win,
                                 fuji_mem.path[fuji_mem.path_sel],
                                 fuji_mem.path_len[fuji_mem.path_sel],
                                 fuji_mem.blit_src,
                                 fuji_mem.blit_dst,
                                 fuji_mem.blit_cnt);
        else if (fuji_blit_xform == FN_BLIT_PATHTILE)
            vcs_render_path_tile(fuji_mem.win,
                                 fuji_mem.path[fuji_mem.path_sel],
                                 fuji_mem.path_len[fuji_mem.path_sel],
                                 fuji_mem.blit_src,
                                 (uint8_t)fuji_mem.blit_dst,
                                 fuji_mem.blit_cnt);
        else
            vcs_blit(fuji_mem.win, fuji_mem.board, fuji_mem.blit_src,
                     fuji_mem.blit_dst, fuji_mem.blit_cnt, fuji_blit_xform);
        /* Published after the blit has landed: there is one request slot, so a client
         * waits for this before the next blit. */
        fuji_mem.win[FN_B_BLITGEN - FN_WINDOW_BASE]++;
    }

    /* The code is rewritten once the client stops sending, so a screen drawn row by row is
     * rebuilt once, not once a row; and a row at a time, so a row or blit the client sends
     * meanwhile waits for one row's code, not the screen's. */
    while (fuji_mem.k36 && (k36.dirty || k36.stale) && !fuji_render_req && !fuji_blit_req)
        k36_build_step(&k36, fuji_k36_code);
}
