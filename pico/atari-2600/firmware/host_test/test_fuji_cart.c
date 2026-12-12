/* test_fuji_cart.c -- a client booted by the split swap (staged and finished on core0,
 * committed on core1) finds the mailbox as a freshly powered cart shows it, and a hybrid goes to
 * its own loop with its map left alone.
 */

#include <stdint.h>
#include <string.h>

#include "check.h"
#include "fuji_cart.h"
#include "fuji_mailbox.h"
#include "fuji_watchdog.h"
#include "fujimail.h"
#include "fujinet.h"
#include "vcs_cart.h"

/* What fuji_cart.c takes from the SDK and the rest of the firmware. */
uint64_t time_us_64(void) { return 0; }
void multicore_reset_core1(void) {}
void multicore_launch_core1(void (*entry)(void)) { (void)entry; }
void vcs_core1_main(void) {}

static unsigned hybrid_loops;
void vcs_serve_hybrid(void) { hybrid_loops++; }

void fuji_watchdog_init(fuji_watchdog_t *dog, int clk_pin, unsigned pwrok_pin, uint32_t dead_us)
{
    (void)dog; (void)clk_pin; (void)pwrok_pin; (void)dead_us;
}

bool fuji_watchdog_gone(fuji_watchdog_t *dog)
{
    (void)dog;
    return false;
}

static unsigned transactions;

static bool link_up(void) { return true; }

static fb_status_t transact(uint8_t device, uint8_t command, const fb_param_t *params,
                            unsigned nparams, const uint8_t *payload, uint16_t payload_len,
                            uint32_t timeout_ms, fb_reply_t *reply)
{
    (void)params; (void)nparams; (void)payload; (void)payload_len; (void)timeout_ms;
    transactions++;
    memset(reply, 0, sizeof *reply);
    reply->device = device;
    reply->command = CMD_FUJI_ACK;
    (void)command;
    return FB_OK;
}

static void send_bare(uint8_t device, uint8_t command, const uint8_t *payload,
                      uint16_t payload_len)
{
    (void)device; (void)command; (void)payload; (void)payload_len;
}

static void arm_swap(void) {}

static const fujimail_port_t port = {
    .poke = fuji_cart_poke,
    .link_up = link_up,
    .transact = transact,
    .send_bare = send_bare,
    .arm_swap = arm_swap,
};

/* An image that claims the mailbox, its status bytes zero as the assembler leaves them. */
static void make_client(uint8_t *img, uint32_t len, uint8_t fill)
{
    uint8_t *fixed = img + len - FN_BANK_SIZE;

    memset(img, fill, len);
    memset(fixed + (FN_R_BASE - FN_FIXED_BASE), 0, FN_R_PAINT_END - FN_R_BASE);
    memcpy(fixed + (FN_R_CLAIM - FN_FIXED_BASE), FN_R_CLAIM_SIG, FN_R_CLAIM_LEN);
}

/* A register write as core0 takes it off the ring: the pair core1 notes for one commit. */
static void reg_write(uint8_t reg, uint8_t value)
{
    fujimail_read_hotspot((uint16_t)(FN_H_REGSEL + reg));
    fujimail_read_hotspot((uint16_t)(FN_H_REGDATA + value));
}

/* A launch as every client makes it: SEQ is ACKSEQ + 1, never 0. */
static uint8_t launch(void)
{
    uint8_t seq = (uint8_t)(vcs_read(&fuji_mem, FN_R_ACKSEQ) + 1u);

    if (seq == 0)
        seq = 1;
    reg_write(FN_REG_SEQ, seq);
    return seq;
}

/* One blit as core1 hands it over; returns FN_B_BLITGEN. */
static uint8_t blit(uint8_t xform, uint16_t src, uint16_t dst, uint8_t cnt)
{
    fuji_mem.blit_src = src;
    fuji_mem.blit_dst = dst;
    fuji_mem.blit_cnt = cnt;
    fuji_blit_xform = xform;
    fuji_blit_req = true;
    fuji_cart_service_deferred();
    return fuji_mem.win[FN_B_BLITGEN - FN_WINDOW_BASE];
}

/* A hybrid: a client image whose board follows the claim. */
static void make_hybrid(uint8_t *img, uint32_t len, uint8_t fill, const char *board)
{
    make_client(img, len, fill);
    memcpy(img + len - FN_BANK_SIZE + (FN_R_BOARD - FN_FIXED_BASE), board, FN_R_BOARD_LEN);
}

static uint8_t kernel_was[2 * FN_K36_NBANK][FN_BANK_SIZE];

static uint8_t config_img[2 * FN_BANK_SIZE];
static uint8_t client_img[4 * FN_BANK_SIZE];
static uint8_t hybrid_img[8 * FN_BANK_SIZE];
static vcsmap_t map_was;

int main(void)
{
    make_client(config_img, sizeof config_img, 0x11);
    make_client(client_img, sizeof client_img, 0x22);

    /* Power-on, as fujiboot.c brings it up. */
    fujimail_init(&port);
    fuji_cart_init(config_img, sizeof config_img);
    fujimail_paint();

    /* CONFIG's one transaction uses SEQ 1, which is also the client's first. */
    CHECK_EQ(launch(), 1);
    CHECK_EQ(transactions, 1);
    CHECK_EQ(vcs_read(&fuji_mem, FN_R_ACKSEQ), 1);

    /* The push lands in the idle buffer, core1 swaps at the stub's store, core0 finishes. */
    memcpy(fuji_cart_stage_buffer(), client_img, sizeof client_img);
    fuji_cart_stage(sizeof client_img);
    fuji_cart_serve_staged();
    fuji_cart_finish_swap();

    CHECK(fuji_mem.mailbox);
    CHECK_EQ(hybrid_loops, 0);
    CHECK_EQ(vcs_read(&fuji_mem, FN_R_MAGIC0), 'F');
    CHECK_EQ(vcs_read(&fuji_mem, FN_R_MAGIC1), 'N');
    CHECK_EQ(vcs_read(&fuji_mem, FN_R_PROTO_VER), FN_PROTO_VER);
    CHECK_EQ(vcs_read(&fuji_mem, FN_R_STATUS), FN_R_STATUS_LINK);
    CHECK_EQ(vcs_read(&fuji_mem, FN_R_ACKSEQ), 0);

    /* The client's first launch is answered. */
    CHECK_EQ(launch(), 1);
    CHECK_EQ(transactions, 2);
    CHECK_EQ(vcs_read(&fuji_mem, FN_R_ACKSEQ), 1);

    /* FN_BLIT_K36BG: with the kernel off it does nothing but count; on, it rewrites the code. */
    {
        uint8_t gen = fuji_mem.win[FN_B_BLITGEN - FN_WINDOW_BASE];

        CHECK_EQ(blit(FN_BLIT_K36BG, 0, 3, 0xC6), (uint8_t)(gen + 1));
        CHECK(!fuji_mem.k36);
        blit(FN_BLIT_K36, 0xFF01, 0, 0);
        CHECK(fuji_mem.k36);
        memcpy(kernel_was, fuji_k36_code, sizeof kernel_was);
        CHECK_EQ(blit(FN_BLIT_K36BG, 0, 3, 0xC6), (uint8_t)(gen + 3));
        CHECK(memcmp(kernel_was, fuji_k36_code, sizeof kernel_was) != 0);
    }

    /* The text grid: a run out of the selected path buffer, then the window over it. The
     * same window again rebuilds nothing. */
    {
        uint8_t gen = fuji_mem.win[FN_B_BLITGEN - FN_WINDOW_BASE];

        blit(FN_BLIT_TGRID, (24 << 8) | 80, 0, 0);
        fuji_mem.path_sel = 2;
        memcpy(fuji_mem.path[2], "HELLO, WORLD", 12);
        fuji_mem.path_len[2] = 12;
        blit(FN_BLIT_TPUT, 7, (13 << 8) | 0, 20);
        memcpy(kernel_was, fuji_k36_code, sizeof kernel_was);
        CHECK_EQ(blit(FN_BLIT_TVIEW, 0, (13 << 8) | 5, '_'), (uint8_t)(gen + 3));
        CHECK(memcmp(kernel_was, fuji_k36_code, sizeof kernel_was) != 0);
        memcpy(kernel_was, fuji_k36_code, sizeof kernel_was);
        blit(FN_BLIT_TVIEW, 0, (13 << 8) | 5, '_');
        CHECK(memcmp(kernel_was, fuji_k36_code, sizeof kernel_was) == 0);
        blit(FN_BLIT_TSCROLL, (13 << 8) | 0, 1, ' ');
        blit(FN_BLIT_TVIEW, 0, 0, 0);
        CHECK(memcmp(kernel_was, fuji_k36_code, sizeof kernel_was) != 0);
        blit(FN_BLIT_TGRID, 0, 0, 0);
    }

    /* A hybrid: its F6 board with the mailbox in the last bank, served by its own loop. */
    make_hybrid(hybrid_img, sizeof hybrid_img, 0x33, "F6");
    memcpy(fuji_cart_stage_buffer(), hybrid_img, sizeof hybrid_img);
    CHECK_EQ(fuji_cart_stage(sizeof hybrid_img), 0);
    fuji_cart_serve_staged();
    fuji_cart_finish_swap();
    CHECK_EQ(hybrid_loops, 1);
    CHECK(fuji_mem.mailbox);
    CHECK_EQ(fuji_mem.map.kind, VCSMAP_F6);
    CHECK(fuji_mem.map.mailbox == fuji_mem.win + FN_BANK_SIZE);
    CHECK_EQ(vcs_read(&fuji_mem, FN_R_MAGIC0), 0x33);   /* bank 0: the game's own */
    vcs_read(&fuji_mem, 0x1FF9);                       /* to the FujiNet bank */
    CHECK_EQ(vcs_read(&fuji_mem, FN_R_MAGIC0), 'F');
    CHECK(!fuji_mem.k36);

    /* Its frames would enter through FN_HOT_BANK, which a hybrid lacks: no kernel. */
    blit(FN_BLIT_K36, 0xFF01, 0, 0);
    CHECK(!fuji_mem.k36);

    /* Staging would rebuild the live map under core1, so a push is turned away. */
    memcpy(&map_was, &fuji_mem.map, sizeof map_was);
    memcpy(fuji_cart_stage_buffer(), client_img, sizeof client_img);
    CHECK_EQ(fuji_cart_stage(sizeof client_img), FN_BOOT_ERR_STOREBUSY);
    CHECK(memcmp(&map_was, &fuji_mem.map, sizeof map_was) == 0);
    CHECK(!fuji_have_staged);

    return check_done("test_fuji_cart");
}
