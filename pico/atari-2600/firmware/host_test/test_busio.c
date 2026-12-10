/* test_busio.c -- the bus decode and the write-sampling model, which MAME can't test: its
 * cart device gets a clean byte on a write (write8sm_delegate). Expectations come from the
 * rules in fuji_mailbox.h and vcs_cart.h, not from calling the decoder.
 */

#include <stdio.h>
#include <string.h>

#include "fuji_mailbox.h"
#include "vcs_cart.h"

static int fails;
#define CHECK(cond, ...) do {                                   \
        if (!(cond)) {                                          \
            fprintf(stderr, "FAIL: "); fprintf(stderr, __VA_ARGS__); \
            fprintf(stderr, "\n"); fails++;                     \
        }                                                       \
    } while (0)

static uint8_t image[4 * FN_BANK_SIZE];
static vcs_mem_t m;

static vcs_ev_t wr(uint16_t a, uint8_t v, uint8_t *p, uint8_t *q)
{
    uint8_t x = 0, y = 0;
    vcs_ev_t e = vcs_write(&m, a, v, &x, &y);
    if (p) *p = x;
    if (q) *q = y;
    return e;
}

/* Open the decode gate the way a client does. */
static void arm(void)
{
    wr(FN_H_REGSEL + FN_HOT_ARM1, FN_ARM_MAGIC1, 0, 0);
    wr(FN_H_REGSEL + FN_HOT_ARM2, FN_ARM_MAGIC2, 0, 0);
}

static void reset_image(int claim)
{
    memset(image, 0, sizeof image);
    /* The fixed half is the LAST 2K of the image; the claim sits inside it. */
    if (claim)
        memcpy(image + sizeof image - FN_BANK_SIZE
                     + (FN_R_CLAIM - FN_FIXED_BASE),
               FN_R_CLAIM_SIG, FN_R_CLAIM_LEN);
    /* Something recognizable in each bank, to prove banking moves the window. */
    for (unsigned b = 0; b < sizeof image / FN_BANK_SIZE; b++)
        image[b * FN_BANK_SIZE] = (uint8_t)(0xB0 + b);
    memset(&m, 0, sizeof m);
    vcs_set_image(&m, image, sizeof image);
}

static void test_geometry(void)
{
    /* A12 is the entire chip select: everything below $1000 is not ours. */
    CHECK(!vcs_selected(0x0000) && !vcs_selected(0x0FFF),
          "A12 low must not select the cartridge");
    CHECK(vcs_selected(0x1000) && vcs_selected(0x1FFF),
          "A12 high must select the cartridge");

    /* Exactly two pages are write-only, and they are the two the client is
     * forbidden to read. Everything else the cart drives. */
    for (unsigned p = 0; p < 16; p++) {
        uint16_t a = (uint16_t)(0x1000u + p * 0x100u);
        int want = (a == FN_H_REGSEL) || (a == FN_TX_BASE);
        CHECK(vcs_tristate(a) == want,
              "page $%04X tri-state: want %d", a, want);
    }

    /* The reset vector must live in the fixed half, or a console RESET with a
     * non-zero bank mapped would fetch from whatever happened to be there. */
    CHECK(FN_VEC_RESET >= FN_FIXED_BASE, "the reset vector is in the banked half");
    CHECK(FN_R_CLAIM >= FN_FIXED_BASE, "the claim is in the banked half");
    /* fujimail_paint() zeroes one contiguous run, so these must be ordered. */
    CHECK(FN_R_DATA < FN_R_BASE && FN_R_BASE < FN_R_PAINT_END,
          "the paint span is not ordered");
    CHECK(FN_R_PAINT_END <= FN_R_CLAIM, "painting would erase the claim");
    CHECK(FN_R_NSLICES * FN_R_SLICE_LEN == 1024,
          "slices do not add up to FUJIMAIL_RX_MAX");
}

static void test_arming_gate(void)
{
    uint8_t a8, b8;

    reset_image(1);
    CHECK(m.mailbox, "a claiming image must bring the mailbox up");
    CHECK(!m.armed, "the decode gate must start closed");

    /* Closed, nothing decodes -- this is the 7800-BIOS probe defense. */
    wr(FN_H_REGSEL + FN_REG_DEVICE, 0x70, 0, 0);
    CHECK(wr(FN_H_COMMIT, 0x70, &a8, &b8) == VCS_EV_NONE,
          "a register write decoded before the gate opened");
    CHECK(wr(FN_TX_BASE, 0x5A, 0, 0) == VCS_EV_NONE,
          "a TX append decoded before the gate opened");

    /* The wrong values, or the wrong order, must not open it. */
    wr(FN_H_REGSEL + FN_HOT_ARM1, 0x00, 0, 0);
    wr(FN_H_REGSEL + FN_HOT_ARM2, FN_ARM_MAGIC2, 0, 0);
    CHECK(!m.armed, "the gate opened on a wrong first magic");
    wr(FN_H_REGSEL + FN_HOT_ARM2, FN_ARM_MAGIC2, 0, 0);
    wr(FN_H_REGSEL + FN_HOT_ARM1, FN_ARM_MAGIC1, 0, 0);
    CHECK(!m.armed, "the gate opened on a reversed sequence");
    /* Anything in between breaks the pair. */
    wr(FN_H_REGSEL + FN_HOT_ARM1, FN_ARM_MAGIC1, 0, 0);
    wr(FN_H_REGSEL + FN_REG_CMD, 0x00, 0, 0);
    wr(FN_H_REGSEL + FN_HOT_ARM2, FN_ARM_MAGIC2, 0, 0);
    CHECK(!m.armed, "an intervening store did not break the arming pair");

    CHECK(wr(FN_H_REGSEL + FN_HOT_ARM1, FN_ARM_MAGIC1, 0, 0) == VCS_EV_NONE,
          "the first arming store is not an event by itself");
    CHECK(wr(FN_H_REGSEL + FN_HOT_ARM2, FN_ARM_MAGIC2, 0, 0) == VCS_EV_ARMED,
          "the ordered pair did not open the gate");
    CHECK(m.armed, "the gate did not latch open");
}

static void test_arm_commit(void)
{
    uint8_t reg, val;

    reset_image(1);
    arm();

    /* The ordinary shape: arm, then commit carrying the value. */
    CHECK(wr(FN_H_REGSEL + FN_REG_DEVICE, 0xFF, 0, 0) == VCS_EV_NONE,
          "arming is not itself a register write");
    CHECK(wr(FN_H_COMMIT, 0x70, &reg, &val) == VCS_EV_REG,
          "the commit did not produce a register write");
    CHECK(reg == FN_REG_DEVICE && val == 0x70,
          "register write carried reg $%02X val $%02X", reg, val);

    /* ONE stray access must mutate nothing. A commit with nothing armed is a
     * no-op: the arm above was spent. */
    CHECK(wr(FN_H_COMMIT, 0x99, &reg, &val) == VCS_EV_NONE,
          "a second commit reused a spent arm");

    /* An arm with no commit is simply replaced by the next arm. */
    wr(FN_H_REGSEL + FN_REG_CMD, 0, 0, 0);
    wr(FN_H_REGSEL + FN_REG_NPARAM, 0, 0, 0);
    CHECK(wr(FN_H_COMMIT, 0x03, &reg, &val) == VCS_EV_REG && reg == FN_REG_NPARAM,
          "a stale arm survived a later one");

    /* A one-shot operation must NOT disturb an armed register. */
    wr(FN_H_REGSEL + FN_REG_CMD, 0, 0, 0);
    wr(FN_H_REGSEL + FN_HOT_BANK + 1, 0, 0, 0);
    CHECK(wr(FN_H_COMMIT, 0xC4, &reg, &val) == VCS_EV_REG
          && reg == FN_REG_CMD && val == 0xC4,
          "a bank select broke up an armed register pair");
}

static void test_tx_and_ops(void)
{
    uint8_t reg, val;

    reset_image(1);
    arm();

    /* Any write in the TX page appends. With a $00 base low byte the index can't carry,
     * so STA abs,X's dummy read lands on the same address. */
    for (unsigned i = 0; i < 256; i += 37) {
        CHECK(wr((uint16_t)(FN_TX_BASE + i), (uint8_t)i, &reg, &val) == VCS_EV_TX
              && val == (uint8_t)i,
              "TX append failed at offset %u", i);
    }

    /* Bank select covers exactly the declared range and nothing else. */
    CHECK(wr(FN_H_REGSEL + FN_HOT_BANK, 0, &reg, &val) == VCS_EV_BANK && val == 0,
          "bank 0 select");
    CHECK(wr(FN_H_REGSEL + FN_HOT_BANK_LAST, 0, &reg, &val) == VCS_EV_BANK
          && val == FN_HOT_BANK_LAST - FN_HOT_BANK, "last bank select");
    CHECK(wr(FN_H_REGSEL + FN_HOT_BANK_LAST + 1, 0, &reg, &val) != VCS_EV_BANK,
          "past the last bank still decoded as a bank select");

    /* The swap is armed-only: an unarmed hotspot must be inert, so a runaway
     * cannot replace the image out from under a running client. */
    CHECK(wr(FN_H_REGSEL + FN_HOT_SWAP, 0, 0, 0) == VCS_EV_NONE,
          "an unarmed swap fired");
    m.swap_armed = true;
    CHECK(wr(FN_H_REGSEL + FN_HOT_SWAP, 0, 0, 0) == VCS_EV_SWAP,
          "an armed swap did not fire");

    /* Render and blit ops. */
    CHECK(wr(FN_H_REGSEL + FN_HOT_TROW, 7, &reg, &val) == VCS_EV_TROW && val == 7,
          "text row select");
    CHECK(wr(FN_H_REGSEL + FN_HOT_TCHR, 'A', &reg, &val) == VCS_EV_TCHR && val == 'A',
          "text character append");
    CHECK(wr(FN_H_REGSEL + FN_HOT_TEND, 0, &reg, &val) == VCS_EV_TEND,
          "text row render");
    wr(FN_H_REGSEL + FN_HOT_BLIT_SL, 0x34, 0, 0);
    wr(FN_H_REGSEL + FN_HOT_BLIT_SH, 0x12, 0, 0);
    wr(FN_H_REGSEL + FN_HOT_BLIT_DL, 0x78, 0, 0);
    wr(FN_H_REGSEL + FN_HOT_BLIT_DH, 0x56, 0, 0);
    wr(FN_H_REGSEL + FN_HOT_BLIT_CNT, 0x40, 0, 0);
    CHECK(m.blit_src == 0x1234 && m.blit_dst == 0x5678 && m.blit_cnt == 0x40,
          "blit parameters latched as src $%04X dst $%04X cnt $%02X",
          m.blit_src, m.blit_dst, m.blit_cnt);
    CHECK(wr(FN_H_REGSEL + FN_HOT_BLIT_GO, FN_BLIT_TEXT, &reg, &val) == VCS_EV_BLIT
          && val == FN_BLIT_TEXT, "blit fire");
}

static void test_painted_window_is_read_only(void)
{
    reset_image(1);
    arm();

    /* A console store into the painted window must be DROPPED, not allowed to
     * corrupt a reply the client is halfway through reading. */
    uint16_t probes[] = { FN_T_BASE, FN_R_DATA, FN_R_BASE, FN_R_CLAIM, 0x1000 };
    for (unsigned i = 0; i < sizeof probes / sizeof probes[0]; i++) {
        uint8_t before = m.win[probes[i] - FN_WINDOW_BASE];
        CHECK(wr(probes[i], 0x5A, 0, 0) == VCS_EV_NONE,
              "a store at $%04X decoded as an event", probes[i]);
        CHECK(m.win[probes[i] - FN_WINDOW_BASE] == before,
              "a store at $%04X changed the served window", probes[i]);
    }
}

static void test_claim_and_banking(void)
{
    /* An image with no claim leaves the mailbox dead for the session. */
    reset_image(0);
    CHECK(!m.mailbox, "an unclaiming image brought the mailbox up");
    arm();
    CHECK(!m.armed, "the gate opened on an unclaiming image");
    CHECK(wr(FN_TX_BASE, 0x5A, 0, 0) == VCS_EV_NONE,
          "an unclaiming image still decoded a TX append");

    /* Banking moves the low 2K and leaves the fixed half alone. */
    reset_image(1);
    CHECK(vcs_read(&m, FN_BANK_BASE) == 0xB0, "bank 0 is not mapped at reset");
    uint8_t fixed_before = vcs_read(&m, FN_R_CLAIM);
    vcs_set_bank(&m, 2);
    CHECK(vcs_read(&m, FN_BANK_BASE) == 0xB2, "bank 2 is not being served");
    CHECK(vcs_read(&m, FN_R_CLAIM) == fixed_before,
          "a bank switch disturbed the fixed half");
    CHECK(vcs_read(&m, FN_B_BANK) == 2, "the live bank is not published");
    /* Out of range serves open bus rather than folding onto something that
     * looks like code. */
    vcs_set_bank(&m, 200);
    CHECK(vcs_read(&m, FN_BANK_BASE) == 0xFF,
          "an out-of-range bank served image bytes");
    /* The fixed half is not a selectable bank: it carries the mailbox. */
    vcs_set_bank(&m, (uint8_t)(sizeof image / FN_BANK_SIZE - 1));
    CHECK(vcs_read(&m, FN_BANK_BASE) == 0xFF,
          "the fixed half was selectable as a bank");
}

/* ---- the write-sampling model -------------------------------------------
 * The cart samples D0-D7 while the address is parked and keeps the second-to-last
 * sample; the access shapes below are the 6502's. `float_v` is the undriven bus a read
 * cycle on a write-only page leaves, any value that is not the stored byte.
 */
#define TURNAROUND 0xA5u        /* the bus mid-turnover, after the last cycle */

static unsigned shape_sta_abs(uint8_t *s, uint8_t d)
{
    /* One bus cycle: the CPU drives the data for the whole of it. */
    unsigned n = 0;
    for (unsigned i = 0; i < 30; i++) s[n++] = d;
    s[n++] = TURNAROUND;
    return n;
}

static unsigned shape_sta_abs_x(uint8_t *s, uint8_t d, uint8_t floatv)
{
    /* STA abs,X's dummy read and the write land on one address (page-aligned base), so
     * the cart sees one parked access: float, then the data. */
    unsigned n = 0;
    for (unsigned i = 0; i < 30; i++) s[n++] = floatv;
    for (unsigned i = 0; i < 30; i++) s[n++] = d;
    s[n++] = TURNAROUND;
    return n;
}

static unsigned shape_rmw(uint8_t *s, uint8_t oldv, uint8_t newv, uint8_t floatv)
{
    /* INC/DEC/ASL/LSR/ROL/ROR abs are THREE cycles at one address: read,
     * write the old value, write the new one. */
    unsigned n = 0;
    for (unsigned i = 0; i < 30; i++) s[n++] = floatv;
    for (unsigned i = 0; i < 30; i++) s[n++] = oldv;
    for (unsigned i = 0; i < 30; i++) s[n++] = newv;
    s[n++] = TURNAROUND;
    return n;
}

static void test_sampling(void)
{
    uint8_t s[256];
    unsigned n;

    /* The plain and indexed stores must recover the same byte. */
    for (unsigned d = 0; d < 256; d += 17) {
        n = shape_sta_abs(s, (uint8_t)d);
        CHECK(vcs_recover(s, n) == (uint8_t)d,
              "STA abs recovered $%02X, want $%02X", vcs_recover(s, n), d);
        n = shape_sta_abs_x(s, (uint8_t)d, 0xFF);
        CHECK(vcs_recover(s, n) == (uint8_t)d,
              "STA abs,X recovered $%02X, want $%02X", vcs_recover(s, n), d);
    }

    /* An RMW puts the old value (open bus here) on the bus before the new one, so what
     * the cart keeps has no right answer; tools/checkrom.py rejects those opcodes. */
    n = shape_rmw(s, 0x00, 0x01, 0xFF);
    CHECK(vcs_recover(s, n) != 0x00,
          "the RMW model happens to recover the old value; the test is wrong");

    /* Degenerate sequences must not read off the front of the buffer. */
    s[0] = 0x42;
    CHECK(vcs_recover(s, 1) == 0x42, "a one-sample access");
    CHECK(vcs_recover(s, 0) == 0xFF, "a zero-sample access must not underflow");
}

/* The claim decides: a booted game is served by its real board, a client by our window. */
static void test_booted_game(void)
{
    static uint8_t game[8192];
    unsigned i;

    for (i = 0; i < sizeof game; i++)
        game[i] = (uint8_t)(i >> 12);      /* every byte = its bank number */

    memset(&m, 0, sizeof m);
    vcs_set_image(&m, game, sizeof game);

    CHECK(!m.mailbox, "an 8K game with no claim brought the mailbox up");
    CHECK(m.map.kind == VCSMAP_F8, "an 8K image was not detected as F8");

    /* It banks, and the hotspot returns the OLD bank -- MAME's read tap runs
     * after the read. */
    CHECK(vcs_read(&m, 0x1000) == 0, "bank 0 is not served at reset");
    CHECK(vcs_read(&m, 0x1FF9) == 0, "the hotspot returned the new bank");
    CHECK(vcs_read(&m, 0x1000) == 1, "the hotspot did not switch the bank");

    /* A debugger peek must not move it. */
    vcs_read_ex(&m, 0x1FF8, false);
    CHECK(vcs_read(&m, 0x1000) == 1, "a non-committing read moved the bank");

    /* And the write-only pages are NOT tri-stated for a game: $1D and $1E are
     * ours, not the board's, and a game expects ROM there. */
    CHECK(vcs_read(&m, 0x1D00) != 0xFF || game[0x1D00] == 0xFF,
          "a booted game was denied its own $1D00");
    CHECK(vcs_read(&m, 0x1E00) == 1, "a booted game was denied its own $1E00");
}

/* A game on a board the cart does not have is refused when its push closes, never served on
 * one it does: a name the cart does not know, or with no name a size no board takes. A client
 * of any size or name, or a name the cart knows, is fine. */
static void test_refused_game(void)
{
    static uint8_t img[65536];

    memset(img, 0x11, sizeof img);
    memset(&m, 0, sizeof m);
    CHECK(vcsmap_detect(img, 6144) == VCSMAP_NONE, "a 6K game had a board guessed for it");
    CHECK(vcs_gate_image(&m, img, 65536) == FN_BOOT_ERR_NOMAP,
          "a 64K game with no board named was served");
    CHECK(vcs_gate(65536) == 0 && vcs_gate(65536 + 2048) == FN_BOOT_ERR_TOOBIG,
          "MegaBoy's 64K was not the largest image taken");
    CHECK(vcs_gate_image(&m, img, 6144) == FN_BOOT_ERR_NOMAP, "a 6K game was not refused");
    CHECK(vcs_gate_image(&m, img, 8192) == 0, "an 8K game was refused");

    vcs_set_cfg(&m, "F8", 2);
    CHECK(vcs_gate_image(&m, img, 6144) == 0, "a board the cart has was refused");
    vcs_set_cfg(&m, "JVP", 3);
    CHECK(vcs_gate_image(&m, img, 16384) == FN_BOOT_ERR_NOMAP,
          "a JVP game was served as the F6 its size means");
    vcs_set_cfg(&m, "FV", 2);
    CHECK(vcs_gate_image(&m, img, 8192) == FN_BOOT_ERR_NOMAP,
          "an FV game was served as the F8 its size means");
    vcs_set_cfg(&m, "32IN1", 5);
    CHECK(vcs_gate_image(&m, img, 65536) == FN_BOOT_ERR_NOMAP, "a 32-in-1 cart was served");
    vcs_set_cfg(&m, "F0", 2);
    CHECK(vcs_gate_image(&m, img, 65536) == 0, "MegaBoy was refused");

    memcpy(img + 6144 - FN_BANK_SIZE + (FN_R_CLAIM - FN_FIXED_BASE), FN_R_CLAIM_SIG,
           FN_R_CLAIM_LEN);
    CHECK(vcs_gate_image(&m, img, 6144) == 0, "a 6K client named FV was refused");
    vcs_set_cfg(&m, NULL, 0);
    CHECK(vcs_gate_image(&m, img, 6144) == 0, "a 6K client was refused");
}

/* A hybrid: an F6 or F4 game whose last bank keeps the mailbox at $1800-$1F1F, the rest of
 * every bank its own. Only that bank's write pages reach the mailbox, never with a bank select,
 * and its Super Chip is the same RAM in every bank. */
static vcs_ev_t hwr(uint16_t addr, uint8_t value)
{
    uint8_t reg = 0, data = 0;

    return vcs_hybrid_write(&m, addr, value, &reg, &data);
}

static void test_hybrid(void)
{
    static uint8_t img[32768];
    static const struct {
        uint32_t len;
        const char *board, *name, *sc_name;
        vcsmap_kind_t kind;
        uint16_t first_hot;
        unsigned banks;
    } boards[] = {
        { 16384, "F6", "F6FN", "F6SCFN", VCSMAP_F6, 0x1FF6, 4 },
        { 32768, "F4", "F4FN", "F4SCFN", VCSMAP_F4, 0x1FF4, 8 },
    };
    unsigned idx, pos, superchip;

    for (idx = 0; idx < 2; idx++) {
        for (superchip = 0; superchip < 2; superchip++) {
            uint32_t len = boards[idx].len;
            unsigned last = boards[idx].banks - 1u;
            uint8_t *fixed = img + len - FN_BANK_SIZE;
            const char *name = superchip ? boards[idx].sc_name : boards[idx].name;

            for (pos = 0; pos < len; pos++)
                img[pos] = (uint8_t)(pos >> 12);    /* every byte its bank */
            memcpy(fixed + (FN_R_CLAIM - FN_FIXED_BASE), FN_R_CLAIM_SIG, FN_R_CLAIM_LEN);
            memcpy(fixed + (FN_R_BOARD - FN_FIXED_BASE), boards[idx].board, FN_R_BOARD_LEN);
            memset(&m, 0, sizeof m);
            vcs_set_cfg(&m, name, (unsigned)strlen(name));
            CHECK(vcs_gate_image(&m, img, len) == 0, "%s was refused", name);
            vcs_set_image(&m, img, len);
            CHECK(m.mailbox && m.map.kind == boards[idx].kind && m.map.superchip == (superchip != 0),
                  "%s was not served as its board with the mailbox", name);

            /* Bank 0 is a plain board: the arming stores are its own ROM. */
            CHECK(vcs_read(&m, 0x1D00) == 0, "%s: bank 0's $1D00 was not its own", name);
            hwr(FN_H_REGSEL + FN_HOT_ARM1, FN_ARM_MAGIC1);
            hwr(FN_H_REGSEL + FN_HOT_ARM2, FN_ARM_MAGIC2);
            CHECK(!m.armed, "%s: a store outside the FujiNet bank reached the mailbox", name);
            if (superchip)
                hwr(0x1005, 0x5A);

            /* The last bank: the mailbox above $1800, its own code below and in the tail. */
            vcs_read(&m, (uint16_t)(boards[idx].first_hot + last));
            CHECK(vcs_read(&m, 0x1200) == last, "%s: the FujiNet bank's code is not its own",
                  name);
            CHECK(vcs_read(&m, 0x1FF0) == last, "%s: the FujiNet bank's tail is not its own",
                  name);
            CHECK(vcs_read(&m, FN_R_CLAIM) == 'F', "%s: the claim is not served", name);
            CHECK(vcs_read(&m, FN_H_REGSEL) == 0xFF && vcs_read(&m, FN_TX_BASE + 0x80) == 0xFF,
                  "%s: a write page was driven", name);
            m.win[FN_R_DATA - FN_WINDOW_BASE] = 0x77;
            CHECK(vcs_read(&m, FN_R_DATA) == 0x77, "%s: the reply window is not the cart's",
                  name);
            hwr(FN_H_REGSEL + FN_HOT_ARM1, FN_ARM_MAGIC1);
            hwr(FN_H_REGSEL + FN_HOT_ARM2, FN_ARM_MAGIC2);
            CHECK(m.armed, "%s: the FujiNet bank did not arm", name);
            hwr(FN_H_REGSEL + 3, 0);
            CHECK(hwr(FN_H_COMMIT, 0x42) == VCS_EV_REG, "%s: a commit was lost", name);
            CHECK(hwr(FN_TX_BASE + 5, 0x99) == VCS_EV_TX, "%s: a TX store was lost", name);
            CHECK(hwr(FN_H_REGSEL + FN_HOT_BANK + 1, 0) == VCS_EV_NONE && m.map.bank == last,
                  "%s: FN_HOT_BANK acted", name);
            if (superchip)
                CHECK(vcs_read(&m, 0x1085) == 0x5A, "%s: the Super Chip lost a byte", name);

            /* Back to bank 0: nothing of the mailbox is left. */
            vcs_read(&m, boards[idx].first_hot);
            CHECK(vcs_read(&m, 0x1800) == 0 && vcs_read(&m, FN_H_REGSEL) == 0,
                  "%s: bank 0 still shows the mailbox", name);
            CHECK(hwr(FN_TX_BASE, 0x11) == VCS_EV_NONE, "%s: bank 0 took a TX store", name);
        }
    }

    /* A tag for the other size is refused, not served as a client; a claim alone is a client. */
    memset(&m, 0, sizeof m);
    memcpy(img + 16384 - FN_BANK_SIZE + (FN_R_CLAIM - FN_FIXED_BASE), FN_R_CLAIM_SIG,
           FN_R_CLAIM_LEN);
    memcpy(img + 16384 - FN_BANK_SIZE + (FN_R_BOARD - FN_FIXED_BASE), "F4", FN_R_BOARD_LEN);
    CHECK(vcs_gate_image(&m, img, 16384) == FN_BOOT_ERR_NOMAP, "a 16K tagged F4 was served");
    memcpy(img + 32768 - FN_BANK_SIZE + (FN_R_CLAIM - FN_FIXED_BASE), FN_R_CLAIM_SIG,
           FN_R_CLAIM_LEN);
    memcpy(img + 32768 - FN_BANK_SIZE + (FN_R_BOARD - FN_FIXED_BASE), "F6", FN_R_BOARD_LEN);
    CHECK(vcs_gate_image(&m, img, 32768) == FN_BOOT_ERR_NOMAP, "a 32K tagged F6 was served");
    memset(img + 16384 - FN_BANK_SIZE + (FN_R_BOARD - FN_FIXED_BASE), 0, FN_R_BOARD_LEN);
    CHECK(vcs_gate_image(&m, img, 16384) == 0, "a 16K client was refused");
    vcs_set_image(&m, img, 16384);
    CHECK(m.map.kind == VCSMAP_FUJI && !m.map.mailbox, "a 16K client was served as a hybrid");
}

/* The cart holds the working directory, since a path is 256 bytes and the console has
 * 128 of RAM. MAME can't see its pop and pad rules, so they're checked here. */
static void push_path(const char *s)
{
    for (; *s; s++)
        wr(FN_H_REGSEL + FN_HOT_PATH_CH, (uint8_t)*s, 0, 0);
}

static void path_op(uint8_t op)
{
    wr(FN_H_REGSEL + FN_HOT_PATH_OP, op, 0, 0);
}

static void expect_path(const char *want, const char *what)
{
    unsigned n = (unsigned)strlen(want);

    if (m.path_len[m.path_sel] != n
        || memcmp(m.path[m.path_sel], want, n) != 0) {
        fprintf(stderr, "FAIL: %s: path[%u] is \"%.*s\" (%u), want \"%s\"\n",
                what, m.path_sel, (int)m.path_len[m.path_sel],
                (const char *)m.path[m.path_sel],
                (unsigned)m.path_len[m.path_sel], want);
        fails++;
    }
}

static void test_path_buffer(void)
{
    unsigned i;

    reset_image(1);
    arm();

    /* Nothing reaches the buffer before the gate opens -- it is one-shot
     * territory like every other op in the bit7-set half. */
    memset(&m, 0, sizeof m);
    vcs_set_image(&m, image, sizeof image);
    push_path("/hack");
    if (m.path_len[m.path_sel] != 0) {
        fprintf(stderr, "FAIL: the path buffer took bytes before arming\n");
        fails++;
    }

    arm();
    path_op(FN_PATH_RST);
    push_path("/games/atari/");
    expect_path("/games/atari/", "after building it");

    path_op(FN_PATH_POP);
    expect_path("/games/", "popping a directory with its trailing slash");
    path_op(FN_PATH_POP);
    expect_path("/", "popping back to the root");

    /* Walking up from the root is harmless: a browser at the top with the
     * stick pushed left must not underflow into something unmountable. */
    path_op(FN_PATH_POP);
    path_op(FN_PATH_POP);
    expect_path("/", "popping past the root");

    /* A component with no trailing slash -- a FILE -- pops too. */
    path_op(FN_PATH_RST);
    push_path("/a/b/game.bin");
    path_op(FN_PATH_POP);
    expect_path("/a/b/", "popping a filename");

    /* Saturates rather than wrapping. An over-long path is truncated; it
     * never corrupts whatever follows the buffer. */
    path_op(FN_PATH_RST);
    for (i = 0; i < FN_PATH_MAX + 64u; i++)
        wr(FN_H_REGSEL + FN_HOT_PATH_CH, (uint8_t)'x', 0, 0);
    if (m.path_len[m.path_sel] != FN_PATH_MAX) {
        fprintf(stderr, "FAIL: the path buffer did not saturate at %u "
                        "(got %u)\n", (unsigned)FN_PATH_MAX,
                (unsigned)m.path_len[m.path_sel]);
        fails++;
    }

    /* Exactly 256 bytes, NUL-padded: OPEN_DIRECTORY and SET_DEVICE_FULLPATH read that many. */
    path_op(FN_PATH_RST);
    push_path("/games/");
    if (wr(FN_H_REGSEL + FN_HOT_PATH_OP, FN_PATH_TX, 0, 0)
        != VCS_EV_PATHTX) {
        fprintf(stderr, "FAIL: FN_PATH_TX did not ask for the stream\n");
        fails++;
    }
    for (i = 0; i < FN_PATH_MAX; i++) {
        uint8_t want = (i < 7u) ? (uint8_t)"/games/"[i] : 0u;
        if (vcs_path_byte(&m, i) != want) {
            fprintf(stderr, "FAIL: path payload byte %u is $%02X, want $%02X\n",
                    i, vcs_path_byte(&m, i), want);
            fails++;
            break;
        }
    }
}

/* The ops CONFIG's text editor and copy need, since the console can't read these pages. */
static void test_path_edit(void)
{
    reset_image(1);
    arm();

    /* FN_PATH_POPCH removes a character; FN_PATH_POP, for "..", a component. */
    path_op(FN_PATH_SEL1);
    path_op(FN_PATH_RST);
    push_path("pass");
    path_op(FN_PATH_POPCH);
    expect_path("pas", "backspacing one character");

    /* Backspacing an empty buffer must not wrap the length. */
    path_op(FN_PATH_POPCH);
    path_op(FN_PATH_POPCH);
    path_op(FN_PATH_POPCH);
    path_op(FN_PATH_POPCH);
    path_op(FN_PATH_POPCH);
    expect_path("", "backspacing past empty");

    /* The four buffers are separate: OPEN_DIRECTORY carries a path and a filter, a copy's
     * source survives browsing to its destination, and an edit can be canceled. */
    path_op(FN_PATH_SEL0);
    path_op(FN_PATH_RST);
    push_path("/games/atari/");
    path_op(FN_PATH_SEL1);
    path_op(FN_PATH_RST);
    push_path("*.bin");
    path_op(FN_PATH_SEL2);
    path_op(FN_PATH_RST);
    push_path("/roms/a/game.bin");
    expect_path("/roms/a/game.bin", "buffer 2 after writing three");
    path_op(FN_PATH_SEL1);
    expect_path("*.bin", "buffer 1 survived writing buffer 2");
    path_op(FN_PATH_SEL0);
    expect_path("/games/atari/", "buffer 0 survived writing buffers 1 and 2");

    /* SEED then COMMIT is an edit; not committing cancels it. */
    path_op(FN_PATH_SEL1);
    path_op(FN_PATH_SEED);
    path_op(FN_PATH_SEL3);
    expect_path("*.bin", "SEED copied the filter into the scratch");
    path_op(FN_PATH_POPCH);
    path_op(FN_PATH_POPCH);
    path_op(FN_PATH_POPCH);
    push_path("rom");
    expect_path("*.rom", "editing the scratch");
    path_op(FN_PATH_SEL1);
    expect_path("*.bin", "the original is untouched until COMMIT -- cancel");
    path_op(FN_PATH_COMMIT);
    expect_path("*.rom", "COMMIT accepted the edit");

    /* COMMIT with the scratch selected does nothing, so the mistake loses no buffer. */
    path_op(FN_PATH_SEL3);
    path_op(FN_PATH_COMMIT);
    path_op(FN_PATH_SEED);
    expect_path("*.rom", "COMMIT and SEED on the scratch are inert");

    /* A shorter value must not leave the tail of the longer one behind: the
     * length is what the payload is cut to, so a stale tail would be sent. */
    path_op(FN_PATH_SEL3);
    path_op(FN_PATH_RST);
    push_path("ab");
    path_op(FN_PATH_SEL0);
    path_op(FN_PATH_COMMIT);
    expect_path("ab", "COMMIT of a shorter value truncates the target");

    path_op(FN_PATH_SEL0);
    path_op(FN_PATH_RST);
    push_path("/games/atari/");

    /* FN_B_PATHLEN follows the selection, though a select changes no buffer. */
    path_op(FN_PATH_SEL0);
    if (m.win[FN_B_PATHLEN - FN_WINDOW_BASE] != 13u) {
        fprintf(stderr, "FAIL: FN_B_PATHLEN is %u after SEL0, want 13\n",
                m.win[FN_B_PATHLEN - FN_WINDOW_BASE]);
        fails++;
    }
    path_op(FN_PATH_SEL1);
    if (m.win[FN_B_PATHLEN - FN_WINDOW_BASE] != 5u) {
        fprintf(stderr, "FAIL: FN_B_PATHLEN is %u after SEL1, want 5\n",
                m.win[FN_B_PATHLEN - FN_WINDOW_BASE]);
        fails++;
    }
    path_op(FN_PATH_SEL2);
    if (m.win[FN_B_PATHLEN - FN_WINDOW_BASE] != 16u) {
        fprintf(stderr, "FAIL: FN_B_PATHLEN is %u after SEL2, want 16\n",
                m.win[FN_B_PATHLEN - FN_WINDOW_BASE]);
        fails++;
    }

    path_op(FN_PATH_SEL0);
}

int main(void)
{
    test_geometry();
    test_arming_gate();
    test_arm_commit();
    test_tx_and_ops();
    test_painted_window_is_read_only();
    test_claim_and_banking();
    test_sampling();
    test_booted_game();
    test_refused_game();
    test_hybrid();
    test_path_buffer();
    test_path_edit();

    if (fails) {
        printf("test_busio: %d failures\n", fails);
        return 1;
    }
    printf("test_busio: PASS (decode, arming gate, arm/commit interlock, "
           "banking, claim, booted games, refused games, hybrids, the cartridge-held working "
           "directory, "
           "and the write-sampling model)\n");
    return 0;
}
