/* fuji_mailbox.h -- the ZX Spectrum card's mailbox, card page ZX_PAGE_MAILBOX: the reply
 * window at 0x000, the status page at 0x400, register writes at 0x500 (the address picks
 * the register, the data is its value; 0x600 does the same), the TX stream at 0x700. The
 * firmware, the MAME device and the host tests share it; the FujiNet ROM and the clients
 * mirror it by hand in fujinet-dbc-clients' zxspectrum/rom/zxmail.inc. */

#ifndef FUJI_MAILBOX_H
#define FUJI_MAILBOX_H

#include "fuji_mailbox_proto.h"

#define FN_ARENA_SIZE    0x1000

/* ---------------- card -> Spectrum: painted memory ---------------- */

#define FN_R_DATA        0x000
#define FN_R_SLICE_LEN   0x400
#define FN_R_NSLICES     1

#define FN_R_BASE        0x400
#define FN_R_ACKSEQ      0x400
#define FN_R_STATUS      0x401
#define FN_R_ERR         0x402
#define FN_R_REPLY_CMD   0x403
#define FN_R_RXLEN_LO    0x404
#define FN_R_RXLEN_HI    0x405
#define FN_R_BOOT_STATE  0x406
#define FN_R_BOOT_PCT    0x407
#define FN_R_BOOT_ERR    0x408
#define FN_R_MAGIC0      0x409    /* 'F'                                     */
#define FN_R_MAGIC1      0x40A    /* 'N'                                     */
#define FN_R_PROTO_VER   0x40B
#define FN_PROTO_VER     1
#define FN_R_SLICE_ECHO  0x40C
#define FN_R_MODE        0x412    /* ZX_MODE_*                               */
#define FN_R_LINK        0x415
#define FN_R_BOOT_GOT0   0x416
#define FN_R_BOOT_TOT0   0x419

/* The card's own status, after the shared fields. */
#define FN_R_MODEL       0x420    /* ZX_MODEL_* the card detected            */
#define FN_R_KIND        0x421    /* ZX_KIND_* staged                        */
#define FN_R_CMD_SEQ     0x423    /* echoes FN_REG_CARD_SEQ when a card command is done */
#define FN_R_CMD_ERR     0x424    /* ZX_CERR_* of the last card command      */
#define FN_R_SETTINGS    0x430    /* ZX_SET_* bits in force                  */
#define FN_R_FORCED      0x431    /* settings the DIP switches force off     */
#define FN_R_PORT7FFD    0x435    /* the paging and border the card last saw written, */
#define FN_R_PORT1FFD    0x436    /* for a snapshot: the Z80 can't read them back      */
#define FN_R_BORDER      0x437

#define FN_R_PAINT_END   0x4FC

/* ---------------- Spectrum -> card: writes ---------------- */

#define FN_H_REGSEL      0x500
#define FN_H_REGDATA     0x600
#define FN_H_DATA        0x700
#define FN_H_PAGE_MASK   0xF00

/* Platform registers. A card command is its arguments, then FN_REG_CARD_CMD, then
 * FN_REG_CARD_SEQ; the card answers in FN_R_CMD_*. */
#define FN_REG_CARD_ARG  0x14     /* 0x14-0x1B: eight argument bytes         */
#define FN_REG_CARD_CMD  0x1C
#define FN_REG_CARD_SEQ  0x1D

/* FN_REG_CARD_CMD values. */
enum zx_card_cmd {
    ZX_CMD_NONE = 0,
    ZX_CMD_RESET = 1,             /* arg0 ZX_RESET_*: reset the Spectrum into it */
    ZX_CMD_SETTINGS = 2,          /* arg0 bits to set, arg1 bits to clear, kept in flash */
};

/* ZX_CMD_RESET's argument. */
enum zx_reset_to {
    ZX_RESET_BASIC = 0,           /* the Spectrum's own ROM, card window off  */
    ZX_RESET_CONFIG = 1,          /* the FujiNet ROM, which runs CONFIG       */
    ZX_RESET_STAGED = 2,          /* the staged cartridge                     */
};

/* FN_R_CMD_ERR values. */
enum zx_card_err {
    ZX_CERR_OK = 0,
    ZX_CERR_BADCMD = 1,
    ZX_CERR_NOIMAGE = 2,          /* nothing staged                           */
};

/* FN_R_KIND values. */
enum zx_image_kind {
    ZX_KIND_NONE = 0,
    ZX_KIND_CARTRIDGE = 1,        /* a 16K Interface 2 cartridge              */
};

/* FN_R_MODE values. */
enum zx_mode {
    ZX_MODE_NATIVE = 0,           /* the FujiNet ROM and its traps            */
    ZX_MODE_CARTRIDGE = 1,        /* an Interface 2 cartridge is the ROM      */
    ZX_MODE_SPECTRANET = 2,       /* the SpectraNet firmware and its W5100    */
};

/* FN_R_MODEL values. */
enum zx_model {
    ZX_MODEL_UNKNOWN = 0,
    ZX_MODEL_48K = 1,             /* 16K, 48K and 48K+: one ROM               */
    ZX_MODEL_128K = 2,            /* 128K and grey +2: two ROMs, 7FFD         */
    ZX_MODEL_PLUS3 = 3,           /* +2A, +2B, +3: four ROMs, 7FFD and 1FFD   */
};

#include "fuji_mailbox_check.h"

#endif /* FUJI_MAILBOX_H */
