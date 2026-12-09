/* test_fuji_cart.c -- a client booted by the split swap (staged and finished on core0,
 * committed on core1) finds the mailbox as a freshly powered cart shows it.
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

static uint8_t kernel_was[2 * FN_K36_NBANK][FN_BANK_SIZE];

static uint8_t config_img[2 * FN_BANK_SIZE];
static uint8_t client_img[4 * FN_BANK_SIZE];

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

    return check_done("test_fuji_cart");
}
