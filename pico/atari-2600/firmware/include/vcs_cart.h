/* vcs_cart.h -- the 6507 bus as seen from inside an Atari 2600 cartridge, static inline so
 * core1, the MAME device and the host tests compile one implementation.
 *
 * The edge carries A0-A12, D0-D7, +5V and GND: no R/W, clock or reset. A read of a write port
 * looks exactly like a write, so registers are armed then committed, and a written byte is
 * recovered from the data bus (vcs_recover()), which is why the write pages are never driven.
 */
#ifndef VCS_CART_H
#define VCS_CART_H

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "fuji_mailbox.h"
#include "vcsar.h"
#include "vcsdpc.h"

/* VCS_CART_HOST_MAPPER: the host emulator (Stella) serves a booted game with its own cartridge
 * classes, so the decode below keeps only the FujiNet layout. */
#ifdef VCS_CART_HOST_MAPPER
/* Longest scheme name a .cfg sibling can carry, NUL included. */
#define VCS_CART_CFG_MAX 16
#else
#include "vcsmap.h"
#endif

/* The mailbox decode runs inside core1's loops, where -Os would leave it a call. */
#if defined(__GNUC__)
#define VCS_CART_INLINE static inline __attribute__((always_inline))
#else
#define VCS_CART_INLINE static inline
#endif

/* What a store meant, once decoded. */
typedef enum {
    VCS_EV_NONE = 0,
    VCS_EV_REG,      /* a completed register write: ev_a = register, ev_b = value */
    VCS_EV_TX,       /* append ev_b to the TX stream                              */
    VCS_EV_BANK,     /* map bank ev_b into the low 2K                             */
    VCS_EV_SWAP,     /* serve the staged image                                    */
    VCS_EV_TROW,     /* begin text row ev_b                                       */
    VCS_EV_TCHR,     /* append character ev_b to the row being composed           */
    VCS_EV_TEND,     /* render the composed row, attribute ev_b                   */
    VCS_EV_BLIT,     /* run the staged blit, transform ev_b                       */
    VCS_EV_ARMED,    /* the decode gate just opened                               */
    VCS_EV_PATHTX,   /* emit the path buffer into the TX stream, padded to 256     */
    VCS_EV_PATHRAW,  /* emit just the path buffer's own bytes                      */
} vcs_ev_t;

/* A path op too long to run between a store and the next fetch; see path_job. */
typedef enum {
    VCS_JOB_NONE = 0,
    VCS_JOB_COPY,    /* job_src over job_dst, job_len bytes */
    VCS_JOB_POP,     /* walk job_dst back to its last '/'   */
} vcs_job_t;

/* Work per step, small enough that core1 still sees the address move on in time. */
#define VCS_JOB_COPY_STEP 8u    /* bytes; FN_PATH_MAX is a multiple of it */
#define VCS_JOB_POP_STEP  2u    /* characters examined                    */

typedef struct {
    /* The 4K the console sees, $1000-$1FFF; the cart paints the reply, status page and text
     * planes into it. Only the fixed half is served from here: the low half goes through
     * `lowbank`, because a bank switch must finish before the next fetch, 838 ns away. */
    uint8_t win[FN_WINDOW_SIZE];

    /* The 2K currently mapped at $1000. Points into the image. */
    const uint8_t *lowbank;

    /* The 36-column kernel's code (vcs_k36.h), K36_BANKS banks, or NULL while it is off. */
    const uint8_t *k36;

    /* The Battleship board being composed: FN_BLIT_HULLS overlays what FN_BLIT_FIELD left,
     * and the planes cannot be read back as characters. */
    uint8_t board[FN_BOARD_CELLS];

    /* The four path buffers, selected by FN_PATH_SEL0..SEL3; see fuji_mailbox.h. */
    uint8_t path[FN_PATH_BUFS][FN_PATH_MAX];
    uint16_t path_len[FN_PATH_BUFS];
    uint8_t path_sel;

    /* COMMIT, SEED and POP walk a buffer, which takes longer than core1 has before the next
     * fetch. With VCS_CART_DEFER_PATH the walk waits here and vcs_path_step() runs it a piece
     * at a time while core1 holds a read; any later path op but a select, and any blit,
     * finishes it first. */
    uint8_t path_job;         /* vcs_job_t                                      */
    uint8_t job_src, job_dst; /* buffers; a pop has only a destination          */
    uint16_t job_pos, job_len;

    /* A scheme named by the pushed image's .cfg sibling, if it had one. */
#ifdef VCS_CART_HOST_MAPPER
    /* The name verbatim, for the host to map onto its own scheme enum.
     * Spent by the next vcs_set_image() exactly as the typed hint is. */
    char cfg_name[VCS_CART_CFG_MAX];
#else
    vcsmap_kind_t hint;
    bool hint_sc;
    bool hint_unknown;        /* the push named a board the cart does not have  */
#endif

    const uint8_t *image;     /* client or booted game                          */
    uint32_t image_size;
    uint8_t bank;             /* which 2K of the image is mapped low            */

    /* What the next swap serves, decided ahead of it by vcs_stage_image(). */
    const uint8_t *next_image;
    uint32_t next_size;
    bool next_mailbox;
#ifndef VCS_CART_HOST_MAPPER
    vcsmap_kind_t next_kind;
#endif

    bool mailbox;             /* the served image claimed the mailbox           */
    bool armed;               /* the decode gate (see FN_HOT_ARM1/ARM2)         */
    uint8_t arm_step;         /* how far through the two-store arming sequence  */
    bool swap_armed;          /* FN_REG_BOOTLOCK was written                    */

    /* The armed register: a lone stray arm carries no value and a lone commit has nothing
     * armed, so one stray mutates nothing. Spent after one use, as in fujimail.c. */
    uint8_t regsel;
    bool regsel_armed;

    /* Staged blit parameters, latched by the FN_HOT_BLIT_* stores. */
    uint16_t blit_src, blit_dst;
    uint8_t blit_cnt;

    /* The text row being composed between FN_HOT_TROW and FN_HOT_TEND, here so the cart and
     * the MAME device hand vcs_render_row() the same fields. As wide as the 36-column kernel's
     * rows; the planes cut it at FN_T_COLS. */
    uint8_t trow;
    uint8_t tbuf[FN_K36_COLS];
    uint8_t tlen;
    uint8_t tattr;            /* FN_HOT_TEND's data                             */

    /* A booted game is served by its own board's mapper; its mailbox is dead by then. Last,
     * as its layouts are large: ahead of the client's fields they would push those out of
     * reach of a load's immediate offset, and cost the client loop instructions. */
#ifndef VCS_CART_HOST_MAPPER
    vcsmap_t map;
#endif
} vcs_mem_t;

/* The largest image that can be served: MegaBoy's 64K. A client is held to MAME's cartridge
 * whitelist by its own build, not here. */
#define VCS_IMAGE_MAX 65536u

/* A client is (N+1) * 2048 bytes, but a game can be any whole number of 2K blocks, or a DPC
 * image, and only the claim tells them apart, once the bytes are in; so accept those and let
 * vcs_set_image() decide. Called at OPEN, before the ESP32 reads the file. */
static inline uint8_t vcs_gate(uint32_t size)
{
    if (size >= VCSDPC_IMAGE_MIN && size <= VCSDPC_IMAGE_MAX)
        return 0;
    if (size && size % VCSAR_LOAD_SIZE == 0u && size <= VCS_IMAGE_MAX)
        return 0;
    if (size < FN_BANK_SIZE || (size % FN_BANK_SIZE) != 0u)
        return FN_BOOT_ERR_NOMAP;
    if (size > VCS_IMAGE_MAX)
        return FN_BOOT_ERR_TOOBIG;
    return 0;
}

/* Recover the byte a store put on the bus: the cart samples D0-D7 while the address is stable
 * and keeps the second-to-last sample, the last being taken as the bus turns over (PlusROM's
 * and Superchip's idiom). MAME hands its device a clean byte, so test_busio.c covers this. */
static inline uint8_t vcs_recover(const uint8_t *samples, unsigned n)
{
    if (n >= 2)
        return samples[n - 2];
    return n ? samples[0] : 0xFFu;
}

/* Console address -> window offset. A12 is the whole chip select. */
static inline bool vcs_selected(uint16_t a)
{
    return (a & 0x1000u) != 0;
}

static inline uint16_t vcs_off(uint16_t a)
{
    return (uint16_t)(a & 0x0FFFu);
}

/* The control and TX pages are never driven. On real hardware a read here
 * returns the floating bus; the client must never do it, and checkrom.py
 * fails any image that does. */
static inline bool vcs_tristate(uint16_t a)
{
    uint16_t p = (uint16_t)(a & 0x0F00u);
    return p == (FN_H_REGSEL & 0x0F00u) || p == (FN_TX_BASE & 0x0F00u);
}

/* `commit` gates the side effects a booted game's mapper has on a READ --
 * every classic 2600 scheme switches banks from the address, so a debugger
 * peek would move the bank under the running game. MAME's device passes
 * !side_effects_disabled(); core1 passes true. */
static inline uint8_t vcs_read_ex(const vcs_mem_t *m, uint16_t a, bool commit)
{
    if (!vcs_selected(a))
        return 0xFF;
#ifdef VCS_CART_HOST_MAPPER
    (void)commit;             /* no read here has a side effect; see below */
    if (vcs_tristate(a))
        return 0xFF;          /* open bus; nothing here is ours to drive */
#else
    if (m->map.kind == VCSMAP_FUJI && vcs_tristate(a))
        return 0xFF;          /* open bus; nothing here is ours to drive */

    if (m->map.kind != VCSMAP_FUJI) {
        int b = vcsmap_serve((vcsmap_t *)&m->map, a, 0xFFu, commit);
        return (b >= 0) ? (uint8_t)b : 0xFFu;
    }
#endif

    uint16_t off = vcs_off(a);
    if (off < FN_BANK_SIZE)
        return m->lowbank ? m->lowbank[off] : 0xFFu;
    return m->win[off];
}

static inline uint8_t vcs_read(const vcs_mem_t *m, uint16_t a)
{
    return vcs_read_ex(m, a, true);
}

/* Republish the path length, so a client knows how much of a 256-byte payload the cart
 * filled. */
static inline void vcs_publish_pathlen(vcs_mem_t *m)
{
    uint16_t n = m->path_len[m->path_sel];

    m->win[FN_B_PATHLEN - FN_WINDOW_BASE] = (uint8_t)(n & 0xFFu);
    m->win[FN_B_PATHLEN + 1 - FN_WINDOW_BASE] = (uint8_t)(n >> 8);
}

/* Byte i of the path payload: the buffer, then NUL padding to exactly 256, because
 * OPEN_DIRECTORY and SET_DEVICE_FULLPATH fail a short payload. */
static inline uint8_t vcs_path_byte(const vcs_mem_t *m, unsigned i)
{
    return (i < m->path_len[m->path_sel]) ? m->path[m->path_sel][i] : 0u;
}

/* One piece of the pending path job. */
static inline void vcs_path_step(vcs_mem_t *m)
{
    if (m->path_job == VCS_JOB_COPY) {
        /* Whole steps even past the end: nothing reads a buffer beyond its length. */
        memcpy(&m->path[m->job_dst][m->job_pos], &m->path[m->job_src][m->job_pos],
               VCS_JOB_COPY_STEP);
        m->job_pos = (uint16_t)(m->job_pos + VCS_JOB_COPY_STEP);
        if (m->job_pos >= m->job_len)
            m->path_job = VCS_JOB_NONE;
    } else if (m->path_job == VCS_JOB_POP) {
        const uint8_t *buf = m->path[m->job_dst];
        unsigned left = VCS_JOB_POP_STEP;

        while (left > 0u && m->job_pos > 1u && buf[m->job_pos - 1u] != (uint8_t)'/') {
            m->job_pos--;
            left--;
        }
        if (m->job_pos <= 1u || buf[m->job_pos - 1u] == (uint8_t)'/') {
            m->path_len[m->job_dst] = m->job_pos;
            m->path_job = VCS_JOB_NONE;
            vcs_publish_pathlen(m);
        }
    }
}

static inline void vcs_path_finish(vcs_mem_t *m)
{
    while (m->path_job != VCS_JOB_NONE)
        vcs_path_step(m);
}

/* Start copying buffer `src` over `dst`. The new length is published at once. */
static inline void vcs_path_copy(vcs_mem_t *m, uint8_t src, uint8_t dst)
{
    m->job_src = src;
    m->job_dst = dst;
    m->job_pos = 0;
    m->job_len = m->path_len[src];
    m->path_len[dst] = m->job_len;
    m->path_job = m->job_len ? VCS_JOB_COPY : VCS_JOB_NONE;
}

/* An access with A12 low: the cart does not answer it, but UA and FE boards watch it. One test
 * per low cycle, since this runs on every zero-page access a game makes. */
static inline void vcs_watch(vcs_mem_t *m, uint16_t a, uint8_t data)
{
#ifdef VCS_CART_HOST_MAPPER
    /* The host's own cartridge class claims these addresses when it needs
     * them -- Stella's CartridgeUA takes $0220/$0240 and CartridgeFE page
     * $01C0 -- so there is nothing for us to watch. */
    (void)m; (void)a; (void)data;
#else
    if (m->map.watch_low)
        (void)vcsmap_serve(&m->map, a, data, true);
#endif
}

/* A store to the mailbox. Returns what it meant; ev_a and ev_b carry the
 * operands. Plain stores into the painted window are DROPPED rather than
 * allowed to corrupt a reply the console is halfway through reading. */
VCS_CART_INLINE vcs_ev_t vcs_mailbox_write(vcs_mem_t *mem, uint16_t addr, uint8_t value,
                                           uint8_t *ev_a, uint8_t *ev_b)
{
    if (!vcs_selected(addr) || !mem->mailbox)
        return VCS_EV_NONE;

    uint16_t off = vcs_off(addr);
    uint16_t page = (uint16_t)(off & 0x0F00u);

    if (page == (FN_TX_BASE & 0x0FFFu)) {
        if (!mem->armed)
            return VCS_EV_NONE;
        /* Anywhere in the page appends, and `sta $1E00,x` cannot carry, so its dummy read
         * lands on this same inert page. */
        *ev_b = value;
        return VCS_EV_TX;
    }

    if (page != (FN_H_REGSEL & 0x0FFFu))
        return VCS_EV_NONE;   /* painted window and banked ROM swallow stores */

    uint8_t low = (uint8_t)(off & 0xFFu);

    /* The arming gate; see FN_ARM_MAGIC1 in fuji_mailbox.h. */
    if (low == FN_HOT_ARM1) {
        mem->arm_step = (value == FN_ARM_MAGIC1) ? 1 : 0;
        return VCS_EV_NONE;
    }
    if (low == FN_HOT_ARM2) {
        if (mem->arm_step == 1 && value == FN_ARM_MAGIC2) {
            mem->arm_step = 0;
            if (!mem->armed) {
                mem->armed = true;
                return VCS_EV_ARMED;
            }
        } else {
            mem->arm_step = 0;
        }
        return VCS_EV_NONE;
    }
    mem->arm_step = 0;
    if (!mem->armed)
        return VCS_EV_NONE;

    if (low < 0x80) {
        /* Arm register `low`. The data is deliberately ignored: the value
         * arrives with the commit, so a lone stray cannot carry one. */
        mem->regsel = low;
        mem->regsel_armed = true;
        return VCS_EV_NONE;
    }

    /* One-shot operations never disturb an armed register, so a stray here cannot break up a
     * pair (fujimail.c's rule too). */
    if (low >= FN_HOT_BANK && low <= FN_HOT_BANK_LAST) {
        *ev_b = (uint8_t)(low - FN_HOT_BANK);
        return VCS_EV_BANK;
    }

    switch (low) {
    case FN_HOT_TROW:
        mem->trow = value;
        mem->tlen = 0;
        *ev_b = value;
        return VCS_EV_TROW;
    case FN_HOT_TCHR:
        /* Saturates rather than wrapping: a client that streams an over-long
         * filename gets it truncated, never the next row corrupted. */
        if (mem->tlen < FN_K36_COLS)
            mem->tbuf[mem->tlen++] = value;
        *ev_b = value;
        return VCS_EV_TCHR;
    case FN_HOT_TEND:  mem->tattr = value; *ev_b = value; return VCS_EV_TEND;

    case FN_HOT_PATH_CH:
        /* Saturates rather than wrapping, for the same reason FN_HOT_TCHR
         * does: an over-long path is truncated, never a buffer corrupted. */
        if (mem->path_job != VCS_JOB_NONE)
            vcs_path_finish(mem);
        if (mem->path_len[mem->path_sel] < FN_PATH_MAX)
            mem->path[mem->path_sel][mem->path_len[mem->path_sel]++] = value;
        vcs_publish_pathlen(mem);
        return VCS_EV_NONE;

    case FN_HOT_PATH_OP:
        /* A pending job lands first, so ops apply in order; a select changes no buffer. */
        if (mem->path_job != VCS_JOB_NONE && (value < FN_PATH_SEL0 || value > FN_PATH_SEL3))
            vcs_path_finish(mem);
        if (value == FN_PATH_RST) {
            mem->path_len[mem->path_sel] = 0;
        } else if (value == FN_PATH_POP) {
            /* "/a/b/c/" -> "/a/b/", "/a/" -> "/", "/" -> "/". A directory is
             * held WITH its trailing separator, so appending a name to it is
             * one store and needs no separator logic on the console. */
            uint16_t len = mem->path_len[mem->path_sel];

            if (len > 1u && mem->path[mem->path_sel][len - 1u] == (uint8_t)'/')
                len--;
            mem->job_dst = mem->path_sel;
            mem->job_pos = len;
            mem->path_job = VCS_JOB_POP;
        } else if (value == FN_PATH_POPCH) {
            /* The editor's backspace; stops at empty. */
            if (mem->path_len[mem->path_sel] > 0u)
                mem->path_len[mem->path_sel]--;
        } else if (value >= FN_PATH_SEL0 && value <= FN_PATH_SEL3) {
            mem->path_sel = (uint8_t)(value - FN_PATH_SEL0);
        } else if (value == FN_PATH_COMMIT) {
            /* Accept an edit: the selected buffer becomes what was typed. */
            if (mem->path_sel != FN_PATH_SCRATCH)
                vcs_path_copy(mem, FN_PATH_SCRATCH, mem->path_sel);
        } else if (value == FN_PATH_SEED) {
            /* Begin an edit. Cancel is never issuing COMMIT, which leaves the original
             * untouched. */
            if (mem->path_sel != FN_PATH_SCRATCH)
                vcs_path_copy(mem, mem->path_sel, FN_PATH_SCRATCH);
        } else if (value == FN_PATH_TX) {
            return VCS_EV_PATHTX;
        } else if (value == FN_PATH_TXRAW) {
            return VCS_EV_PATHRAW;
        }
#ifndef VCS_CART_DEFER_PATH
        vcs_path_finish(mem);     /* MAME, Stella and the host tests have no bus cycle to miss */
#endif
        /* A select changes which length is published, so this has to run for
         * every op, not just the mutating ones. */
        vcs_publish_pathlen(mem);
        return VCS_EV_NONE;
    case FN_HOT_BLIT_SL: mem->blit_src = (uint16_t)((mem->blit_src & 0xFF00u) | value); return VCS_EV_NONE;
    case FN_HOT_BLIT_SH: mem->blit_src = (uint16_t)((mem->blit_src & 0x00FFu) | ((uint16_t)value << 8)); return VCS_EV_NONE;
    case FN_HOT_BLIT_DL: mem->blit_dst = (uint16_t)((mem->blit_dst & 0xFF00u) | value); return VCS_EV_NONE;
    case FN_HOT_BLIT_DH: mem->blit_dst = (uint16_t)((mem->blit_dst & 0x00FFu) | ((uint16_t)value << 8)); return VCS_EV_NONE;
    case FN_HOT_BLIT_CNT: mem->blit_cnt = value; return VCS_EV_NONE;
    case FN_HOT_BLIT_GO:
        if (mem->path_job != VCS_JOB_NONE)
            vcs_path_finish(mem); /* core0 may be about to render a path buffer */
        *ev_b = value;
        return VCS_EV_BLIT;
    case FN_HOT_SWAP:  return mem->swap_armed ? VCS_EV_SWAP : VCS_EV_NONE;
    case FN_HOT_COMMIT:
        /* A commit with nothing armed is a no-op, and the arm is spent. */
        if (!mem->regsel_armed)
            return VCS_EV_NONE;
        mem->regsel_armed = false;
        *ev_a = mem->regsel;
        *ev_b = value;
        return VCS_EV_REG;
    default:           return VCS_EV_NONE;
    }
}

/* A store into cart space: a booted game's board decodes it by address, as real boards do, and
 * a client's mailbox decodes the rest. */
static inline vcs_ev_t vcs_write(vcs_mem_t *mem, uint16_t addr, uint8_t value,
                                 uint8_t *ev_a, uint8_t *ev_b)
{
#ifndef VCS_CART_HOST_MAPPER
    if (mem->map.kind != VCSMAP_FUJI) {
        vcsmap_write(&mem->map, addr, value, true);
        return VCS_EV_NONE;
    }
#endif
    return vcs_mailbox_write(mem, addr, value, ev_a, ev_b);
}

#ifndef VCS_CART_HOST_MAPPER
/* A store to a hybrid: its FujiNet bank's write pages are the mailbox, without a FUJI client's
 * bank selects and swap, and the board takes the rest. core1 has vcs_serve_hybrid() instead. */
static inline vcs_ev_t vcs_hybrid_write(vcs_mem_t *mem, uint16_t addr, uint8_t value,
                                        uint8_t *ev_a, uint8_t *ev_b)
{
    vcs_ev_t event;

    if (!vcs_selected(addr) || vcsmap_wport(&mem->map, addr) <= VCSMAP_RAM_MAX) {
        vcsmap_write(&mem->map, addr, value, true);
        return VCS_EV_NONE;
    }
    event = vcs_mailbox_write(mem, addr, value, ev_a, ev_b);
    return (event == VCS_EV_BANK || event == VCS_EV_SWAP) ? VCS_EV_NONE : event;
}
#endif

/* Map bank b of the image into $1000-$17FF. The high 2K is never banked, so $1FFC is reachable
 * from every bank and RESET is survivable. One pointer assignment, because core1 runs this
 * inline and must finish before the next fetch. An out-of-range bank serves open bus rather
 * than folding onto something that looks like code. */
static inline void vcs_set_bank(vcs_mem_t *m, uint8_t b)
{
    uint32_t base;

    /* While the 36-column kernel is on, its banks; FN_K36_RET maps the client's own back,
     * which `bank` still names. */
    if (m->k36) {
        uint8_t kbank = (uint8_t)(b - FN_K36_BANK0);

        if (kbank < 2u * FN_K36_NBANK) {
            m->lowbank = m->k36 + (uint32_t)kbank * FN_BANK_SIZE;
            m->win[FN_B_BANK - FN_WINDOW_BASE] = b;
            return;
        }
        if (b == FN_K36_RET)
            b = m->bank;
    }

    base = (uint32_t)b * FN_BANK_SIZE;
    m->bank = b;
    if (m->image && base + FN_BANK_SIZE <= m->image_size - FN_BANK_SIZE)
        m->lowbank = m->image + base;
    else if (m->image && m->image_size == 2u * FN_BANK_SIZE && b == 0)
        m->lowbank = m->image;          /* a flat client: one bank, and it is 0 */
    else
        m->lowbank = NULL;              /* open bus */
    m->win[FN_B_BANK - FN_WINDOW_BASE] = b;
}

/* The image's bytes at console address `addr`, as bank `bank` maps them: the low 2K from that
 * bank, the high 2K from the fixed half. NULL unless all `len` bytes are in that one half. */
static inline const uint8_t *vcs_image_at(const vcs_mem_t *mem, uint8_t bank, uint16_t addr,
                                          uint16_t len)
{
    uint16_t off = (uint16_t)(vcs_off(addr) & (FN_BANK_SIZE - 1u));
    uint32_t base;

    if (!mem->image || mem->image_size < 2u * FN_BANK_SIZE || off + len > FN_BANK_SIZE)
        return NULL;
    if (vcs_off(addr) >= FN_BANK_SIZE)
        base = mem->image_size - FN_BANK_SIZE;
    else if ((uint32_t)bank * FN_BANK_SIZE + FN_BANK_SIZE <= mem->image_size - FN_BANK_SIZE)
        base = (uint32_t)bank * FN_BANK_SIZE;
    else
        return NULL;
    return mem->image + base + off;
}

/* The window's top page: status, claim, cold stub and vectors. */
#define VCS_TOP_PAGE     (FN_WINDOW_SIZE - 0x100u)
#define VCS_TOP_PAGE_LEN 0x100u

/* "FUJI" promises the mailbox pages are not the image's own code, so the mailbox stays live
 * after it boots. The fixed half is the last 2K of the image. */
static inline bool vcs_claims(const uint8_t *img, uint32_t len)
{
    return img && len >= FN_BANK_SIZE &&
           memcmp(img + (len - FN_BANK_SIZE) + (FN_R_CLAIM - FN_FIXED_BASE),
                  FN_R_CLAIM_SIG, FN_R_CLAIM_LEN) == 0;
}

/* Does a claimed image name a hybrid's board after the claim, whatever its size? */
static inline bool vcs_hybrid_tagged(const uint8_t *img, uint32_t len)
{
    const uint8_t *board;

    if (!vcs_claims(img, len))
        return false;
    board = img + (len - FN_BANK_SIZE) + (FN_R_BOARD - FN_FIXED_BASE);
    return memcmp(board, "F6", FN_R_BOARD_LEN) == 0 || memcmp(board, "F4", FN_R_BOARD_LEN) == 0;
}

/* A hybrid's 4K banks: 4 for a 16K image tagged "F6", 8 for a 32K one tagged "F4", else 0. */
static inline unsigned vcs_hybrid_banks(const uint8_t *img, uint32_t len)
{
    const uint8_t *board;

    if (!vcs_hybrid_tagged(img, len))
        return 0;
    board = img + (len - FN_BANK_SIZE) + (FN_R_BOARD - FN_FIXED_BASE);
    if (len == 0x4000u && memcmp(board, "F6", FN_R_BOARD_LEN) == 0)
        return 4;
    if (len == 0x8000u && memcmp(board, "F4", FN_R_BOARD_LEN) == 0)
        return 8;
    return 0;
}

#ifndef VCS_CART_HOST_MAPPER
/* The board a game runs on: the one the push named (the ESP32 reads it off the image, or a .cfg
 * beside it does), else the one its size means. VCSMAP_NONE is a board the cart does not have. */
static inline vcsmap_kind_t vcs_game_kind(const vcs_mem_t *mem, const uint8_t *img, uint32_t len,
                                          bool *superchip)
{
    *superchip = mem->hint_sc;
    if (mem->hint_unknown)
        return VCSMAP_NONE;
    if (mem->hint != VCSMAP_NONE)
        return mem->hint;
    return vcsmap_detect(img, len);
}
#endif

/* Once a push is in, with its board named: refuse a game on a board the cart does not have,
 * rather than serve it on one it does. vcs_gate() judged the size at OPEN. */
static inline uint8_t vcs_gate_image(const vcs_mem_t *mem, const uint8_t *img, uint32_t len)
{
#ifdef VCS_CART_HOST_MAPPER
    (void)mem;                          /* the host emulator serves games itself */
#else
    bool superchip;

    if (!vcs_claims(img, len)) {
        vcsmap_kind_t kind = vcs_game_kind(mem, img, len, &superchip);

        if (kind == VCSMAP_NONE || !vcsmap_fits(kind, len))
            return FN_BOOT_ERR_NOMAP;
    }
#endif
    /* Served as a client instead, a hybrid of the wrong size would crash. */
    if (vcs_hybrid_tagged(img, len) && !vcs_hybrid_banks(img, len))
        return FN_BOOT_ERR_NOMAP;
    return 0;
}

/* A swap gets the seven cycles between the stub's store and its JMP ($1FFC), so it comes in
 * three parts. This one decides the next image, ahead of the swap. On the cart it runs on core0
 * while a client is served; the bus ignores the map it readies until the commit sets the kind. */
static inline void vcs_stage_image(vcs_mem_t *mem, const uint8_t *img, uint32_t len)
{
    mem->next_image = img;
    mem->next_size = len;
    mem->next_mailbox = vcs_claims(img, len);

    /* A client gets the FujiNet layout, a hybrid its F6 or F4 board with the push naming its
     * Super Chip, and anything else is a game on the board it shipped on. */
#ifndef VCS_CART_HOST_MAPPER
    vcsmap_kind_t kind = VCSMAP_FUJI;
    bool superchip = false;
    unsigned hybrid = vcs_hybrid_banks(img, len);

    if (hybrid) {
        kind = (hybrid == vcsmap_banks(VCSMAP_F6)) ? VCSMAP_F6 : VCSMAP_F4;
        superchip = mem->hint_sc;
    } else if (!mem->next_mailbox) {
        kind = vcs_game_kind(mem, img, len, &superchip);
    }
    mem->next_kind = kind;
    vcsmap_prepare(&mem->map, img, len, kind, superchip,
                   hybrid ? mem->win + FN_BANK_SIZE : NULL);
#endif
    /* Spend the hint: a mount with no .cfg sibling sends none, and a stale hint would apply to
     * the next image. */
#ifdef VCS_CART_HOST_MAPPER
    mem->cfg_name[0] = '\0';
#else
    mem->hint = VCSMAP_NONE;
    mem->hint_sc = false;
    mem->hint_unknown = false;
#endif
}

/* The swap itself: only what the fetches right after it reach, which is the top page and
 * the bank pointer. */
static inline void vcs_commit_image(vcs_mem_t *mem)
{
    const uint8_t *img = mem->next_image;
    uint32_t len = mem->next_size;

    mem->image = img;
    mem->image_size = len;
    if (img && len >= FN_BANK_SIZE)
        memcpy(mem->win + VCS_TOP_PAGE, img + (len - VCS_TOP_PAGE_LEN), VCS_TOP_PAGE_LEN);
    else
        memset(mem->win + VCS_TOP_PAGE, 0xFF, VCS_TOP_PAGE_LEN);

    mem->mailbox = mem->next_mailbox;
    mem->armed = false;
    mem->arm_step = 0;
    mem->swap_armed = false;
    mem->regsel_armed = false;
    mem->k36 = NULL;
    vcs_set_bank(mem, 0);
    mem->win[FN_B_FLAGS - FN_WINDOW_BASE] = mem->mailbox ? 0x02 : 0x00;
#ifndef VCS_CART_HOST_MAPPER
    vcsmap_set_kind(&mem->map, mem->next_kind);
#endif
}

/* The rest of the window, after the swap: the low half is never served, and the image's own
 * bytes under the planes and the reply are only there until the cart paints them. */
static inline void vcs_finish_image(vcs_mem_t *mem)
{
    memset(mem->win, 0xFF, FN_BANK_SIZE);
    if (mem->image && mem->image_size >= FN_BANK_SIZE)
        memcpy(mem->win + FN_BANK_SIZE, mem->image + (mem->image_size - FN_BANK_SIZE),
               FN_BANK_SIZE - VCS_TOP_PAGE_LEN);
    else
        memset(mem->win + FN_BANK_SIZE, 0xFF, FN_BANK_SIZE - VCS_TOP_PAGE_LEN);
}

/* Serve `img` at once. The fixed half is always the LAST 2K of the image, so a client is
 * (N+1) * 2048 bytes: N banks then the fixed half. */
static inline void vcs_set_image(vcs_mem_t *mem, const uint8_t *img, uint32_t len)
{
    vcs_stage_image(mem, img, len);
    vcs_commit_image(mem);
    vcs_finish_image(mem);
}

/* Take the scheme from a .cfg sibling. Applies to the next image served and
 * to that one only. */
static inline void vcs_set_cfg(vcs_mem_t *m, const char *cfg, unsigned len)
{
#ifdef VCS_CART_HOST_MAPPER
    unsigned n = 0;

    if (cfg) {
        /* Trim at the first control character: the sibling is a text file and
         * arrives with whatever line ending it was written with. */
        while (n < len && n + 1 < VCS_CART_CFG_MAX &&
               (unsigned char)cfg[n] > 0x20u)
            n++;
        memcpy(m->cfg_name, cfg, n);
    }
    m->cfg_name[n] = '\0';
#else
    m->hint = (cfg && len) ? vcsmap_from_name(cfg, len) : VCSMAP_NONE;
    m->hint_sc = (m->hint != VCSMAP_NONE) && vcsmap_name_is_sc(cfg, len);
    m->hint_unknown = cfg && len && m->hint == VCSMAP_NONE;
#endif
}

#endif /* VCS_CART_H */
