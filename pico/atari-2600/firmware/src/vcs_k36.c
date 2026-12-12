/* vcs_k36.c -- see vcs_k36.h.
 *
 * The kernel lines below are Omegamatrix's KERNEL_1 and KERNEL_2 (the solid-color build,
 * FREE_CYCLES_AT_KERNEL_END = 1), byte for byte; test_k36.c holds them to his assembled ROM.
 * The row changeovers are his too, with each row's colors as immediates instead of RAM
 * tables and the cart's bank hand-over in place of his F4 hotspots. Cycle counts in the
 * comments are where each line's last instruction ends, as in his source.
 */

#include <string.h>

#include "vcs_k36.h"

/* 6502 opcodes and the TIA registers the kernel writes. */
enum {
    OP_PHP = 0x08, OP_PHA = 0x48, OP_JMP = 0x4C, OP_NOP = 0xEA, OP_NOPZ = 0x04,
    OP_STY = 0x84, OP_STA = 0x85, OP_STX = 0x86, OP_STAA = 0x8D, OP_TXS = 0x9A,
    OP_STAX = 0x95, OP_LDY = 0xA0, OP_LDX = 0xA2, OP_LDA = 0xA9, OP_LDAA = 0xAD,
};
enum {
    WSYNC = 0x02, COLUP0 = 0x06, COLUP1 = 0x07, COLUBK = 0x09, PF0 = 0x0D, PF1 = 0x0E, PF2 = 0x0F,
    RESP0 = 0x10, GRP0 = 0x1B, GRP1 = 0x1C, ENAM0 = 0x1D, ENAM1 = 0x1E, HMP1 = 0x21,
    HMOVE = 0x2A,
};
/* HMP1 values: eight pixels left for an HMOVE at cycle 74, eight right for an early one. */
enum {
    LEFT74_8 = 0x00, RIGHT_8 = 0x80,
};
/* PF0 values: his black border over the HMOVE comb, and on the band row the band's ends too. */
enum {
    BORDER = 0x30, BANDEND = 0xF0,
};

/* Glacier Belle as Omegamatrix edited it: ASCII 32-127, 3 pixels wide, MSB leftmost. */
static const uint8_t font[96][K36_LINES] = {
    {0,0,0,0,0,0,0,0,0,0,0,0}, /*  32 space */
    {2,2,2,2,2,2,0,0,2,2,0,0}, /*  33 ! */
    {5,5,5,0,0,0,0,0,0,0,0,0}, /*  34 " */
    {1,1,5,7,7,5,5,7,7,5,4,4}, /*  35 # */
    {2,2,7,5,4,6,3,1,5,7,2,2}, /*  36 $ */
    {0,5,5,1,2,2,2,4,5,5,0,0}, /*  37 % */
    {2,7,5,3,2,6,5,5,5,7,3,1}, /*  38 & */
    {2,2,2,2,2,0,0,0,0,0,0,0}, /*  39 ' */
    {1,3,2,6,4,4,4,4,6,2,3,1}, /*  40 ( */
    {4,6,2,3,1,1,1,1,3,2,6,4}, /*  41 ) */
    {0,0,5,5,2,7,7,2,5,5,0,0}, /*  42 * */
    {0,0,2,2,2,7,7,2,2,2,0,0}, /*  43 + */
    {0,0,0,0,0,0,0,2,2,2,4,4}, /*  44 , */
    {0,0,0,0,0,7,7,0,0,0,0,0}, /*  45 - */
    {0,0,0,0,0,0,0,2,2,2,0,0}, /*  46 . */
    {1,1,1,1,2,2,2,2,4,4,4,4}, /*  47 / */
    {2,7,5,5,5,5,5,5,7,2,0,0}, /*  48 0 */
    {2,6,6,2,2,2,2,2,2,2,0,0}, /*  49 1 */
    {6,7,1,1,1,3,6,4,7,7,0,0}, /*  50 2 */
    {7,7,1,1,2,3,1,1,7,6,0,0}, /*  51 3 */
    {1,5,5,5,5,7,7,1,1,1,0,0}, /*  52 4 */
    {7,7,4,6,7,1,1,1,7,6,0,0}, /*  53 5 */
    {3,7,4,6,7,5,5,5,7,2,0,0}, /*  54 6 */
    {7,7,1,1,1,3,2,2,2,2,0,0}, /*  55 7 */
    {3,7,5,5,6,3,5,5,7,2,0,0}, /*  56 8 */
    {2,7,5,5,5,7,3,1,7,6,0,0}, /*  57 9 */
    {0,0,0,2,2,2,0,2,2,2,0,0}, /*  58 : */
    {0,0,0,2,2,2,0,2,2,2,4,4}, /*  59 ; */
    {0,1,1,2,2,4,4,2,2,1,1,0}, /*  60 < */
    {0,0,0,7,7,0,0,7,7,0,0,0}, /*  61 = */
    {0,4,4,2,2,1,1,2,2,4,4,0}, /*  62 > */
    {6,7,1,1,3,2,2,0,2,2,0,0}, /*  63 ? */
    {2,7,5,5,1,3,7,5,7,3,0,0}, /*  64 @ */
    {2,7,5,5,5,7,7,5,5,5,0,0}, /*  65 A */
    {6,7,5,5,6,7,5,5,7,6,0,0}, /*  66 B */
    {3,7,4,4,4,4,4,4,7,3,0,0}, /*  67 C */
    {6,7,5,5,5,5,5,5,7,6,0,0}, /*  68 D */
    {7,7,4,6,6,6,4,4,7,7,0,0}, /*  69 E */
    {7,7,4,4,6,6,4,4,4,4,0,0}, /*  70 F */
    {3,7,4,4,4,5,5,5,7,3,0,0}, /*  71 G */
    {5,5,5,5,7,7,5,5,5,5,0,0}, /*  72 H */
    {7,7,2,2,2,2,2,2,7,7,0,0}, /*  73 I */
    {1,1,1,1,1,1,1,1,7,6,0,0}, /*  74 J */
    {5,5,5,7,6,6,5,5,5,5,0,0}, /*  75 K */
    {4,4,4,4,4,4,4,4,7,7,0,0}, /*  76 L */
    {5,5,7,7,7,5,5,5,5,5,0,0}, /*  77 M */
    {1,1,5,5,7,7,7,5,5,4,4,0}, /*  78 N */
    {2,7,5,5,5,5,5,5,7,2,0,0}, /*  79 O */
    {6,7,5,5,5,7,6,4,4,4,0,0}, /*  80 P */
    {2,7,5,5,5,5,5,5,6,3,1,0}, /*  81 Q */
    {6,7,5,5,5,6,7,5,5,5,0,0}, /*  82 R */
    {3,7,4,4,6,3,1,1,7,6,0,0}, /*  83 S */
    {7,7,2,2,2,2,2,2,2,2,0,0}, /*  84 T */
    {5,5,5,5,5,5,5,5,7,2,0,0}, /*  85 U */
    {5,5,5,5,5,5,7,7,2,2,0,0}, /*  86 V */
    {5,5,5,5,5,7,7,7,5,5,0,0}, /*  87 W */
    {5,5,5,7,2,2,7,5,5,5,0,0}, /*  88 X */
    {5,5,5,5,7,7,2,2,2,2,0,0}, /*  89 Y */
    {7,7,1,1,3,2,6,4,7,7,0,0}, /*  90 Z */
    {3,3,2,2,2,2,2,2,2,2,3,3}, /*  91 [ */
    {4,4,4,4,2,2,2,2,1,1,1,1}, /*  92 backslash */
    {6,6,2,2,2,2,2,2,2,2,6,6}, /*  93 ] */
    {2,2,7,5,5,0,0,0,0,0,0,0}, /*  94 ^ */
    {0,0,0,0,0,0,0,0,0,0,7,7}, /*  95 _ */
    {4,4,6,2,2,0,0,0,0,0,0,0}, /*  96 ` */
    {0,0,2,3,1,3,7,5,7,3,0,0}, /*  97 a */
    {4,4,6,7,5,5,5,5,7,6,0,0}, /*  98 b */
    {0,0,3,7,4,4,4,4,7,3,0,0}, /*  99 c */
    {1,1,3,7,5,5,5,5,7,3,0,0}, /* 100 d */
    {0,0,2,7,5,7,6,4,7,3,0,0}, /* 101 e */
    {1,3,2,2,7,7,2,2,2,2,0,0}, /* 102 f */
    {0,0,3,7,5,5,5,7,3,1,7,6}, /* 103 g */
    {4,4,6,7,5,5,5,5,5,5,0,0}, /* 104 h */
    {2,2,0,2,2,2,2,2,2,2,0,0}, /* 105 i */
    {2,2,0,2,2,2,2,2,2,2,6,4}, /* 106 j */
    {4,4,5,5,7,6,7,5,5,5,0,0}, /* 107 k */
    {6,6,2,2,2,2,2,2,2,2,0,0}, /* 108 l */
    {0,0,5,7,7,7,5,5,5,5,0,0}, /* 109 m */
    {0,0,6,7,5,5,5,5,5,5,0,0}, /* 110 n */
    {0,0,2,7,5,5,5,5,7,2,0,0}, /* 111 o */
    {0,0,6,7,5,5,5,5,7,6,4,4}, /* 112 p */
    {0,0,3,7,5,5,5,5,7,3,1,1}, /* 113 q */
    {0,0,5,7,6,4,4,4,4,4,0,0}, /* 114 r */
    {0,0,3,7,4,6,3,1,7,6,0,0}, /* 115 s */
    {2,2,7,7,2,2,2,2,3,1,0,0}, /* 116 t */
    {0,0,5,5,5,5,5,5,7,3,0,0}, /* 117 u */
    {0,0,5,5,5,5,5,7,2,2,0,0}, /* 118 v */
    {0,0,5,5,5,5,7,7,7,5,0,0}, /* 119 w */
    {0,0,5,5,7,2,2,7,5,5,0,0}, /* 120 x */
    {0,0,5,5,5,5,5,7,3,1,7,6}, /* 121 y */
    {0,0,7,7,1,2,2,4,7,7,0,0}, /* 122 z */
    {1,3,2,2,2,4,4,2,2,2,3,1}, /* 123 { */
    {2,2,2,2,2,2,2,2,2,2,2,2}, /* 124 | */
    {4,6,2,2,2,1,1,2,2,2,6,4}, /* 125 } */
    {0,0,0,0,1,7,7,4,0,0,0,0}, /* 126 ~ */
    {0,0,0,0,0,0,0,0,0,0,0,0}, /* 127 Delete */
};

/* One scanline's operands: the 18 character pairs in screen order, MORPH (KERNEL_2's early
 * GRP0 write, half of each of pairs 0 and 2) and BIT0 (the pixel GRP0's shift loses, drawn
 * with a missile). Pairs 1, 3, 5, 13, 15 and 17 sit one pixel further right than the rest,
 * and pair 0 one pixel further left. */
typedef struct {
    uint8_t pairs[18];
    uint8_t morph, bit0;
} line_t;

static bool pair_shift(unsigned idx)
{
    return idx == 1 || idx == 3 || idx == 5 || idx == 13 || idx == 15 || idx == 17;
}

/* The card suits, at CP437's codes: hearts, diamonds, clubs, spades. */
static const uint8_t suits[4][K36_LINES] = {
    {0,5,7,7,7,7,2,2,0,0,0,0}, /* FN_K36_HEART   */
    {0,0,2,7,7,7,7,2,0,0,0,0}, /* FN_K36_DIAMOND */
    {0,2,2,5,7,5,2,2,7,0,0,0}, /* FN_K36_CLUB    */
    {0,2,2,7,7,7,5,2,7,0,0,0}, /* FN_K36_SPADE   */
};

static const uint8_t *glyph(uint8_t chr)
{
    if (chr >= FN_K36_HEART && chr <= FN_K36_SPADE)
        return suits[chr - FN_K36_HEART];
    if (chr < 32 || chr > 127)
        chr = '?';
    return font[chr - 32];
}

static bool user_code(const k36_t *model, uint8_t chr)
{
    uint8_t idx = (uint8_t)(chr - FN_K36_USER);

    return chr >= FN_K36_USER && (model->loaded[idx >> 3] & (1u << (idx & 7u)));
}

/* One column's part of a pair's seven pixels: a loaded glyph's layer, or a font character's
 * three pixels in its own cell (bits 6-4 even, 2-0 odd). */
static uint8_t column_ink(const k36_t *model, uint8_t chr, unsigned lineno, bool odd)
{
    if (user_code(model, chr))
        return model->user[chr - FN_K36_USER][lineno];
    return (uint8_t)(glyph(chr)[lineno] << (odd ? 0 : 4));
}

/* Each pair is seven pixels, the even column's cell, the pixel between and the odd column's.
 * Pair 0 sits one pixel further left, with its last pixel drawn by BIT0's missile; the shifted
 * pairs take the seven as they are, the rest one place up. */
static void line_ops(const k36_t *model, const uint8_t *text, unsigned lineno, line_t *ops)
{
    unsigned idx;

    for (idx = 0; idx < 18; idx++) {
        uint8_t seven = (uint8_t)((column_ink(model, text[2 * idx], lineno, false)
                                   ^ column_ink(model, text[2 * idx + 1], lineno, true)) & 0x7F);

        if (idx == 0) {
            ops->pairs[0] = (uint8_t)(seven >> 1);
            ops->bit0 = (uint8_t)((seven << 1) & 0x02);
        } else {
            ops->pairs[idx] = pair_shift(idx) ? seven : (uint8_t)(seven << 1);
        }
    }
    ops->morph = (uint8_t)((ops->pairs[0] & 0x07) | (ops->pairs[2] & 0xF8));
}

/* Where code goes: one parity's banks, or a flat buffer for the test. */
typedef struct {
    uint8_t (*banks)[FN_BANK_SIZE];
    uint8_t *buf;
    uint8_t bank;
    uint16_t pos;
} emit_t;

static void put(emit_t *sink, uint8_t byte)
{
    sink->buf[sink->pos++] = byte;
}

static void put2(emit_t *sink, uint8_t opcode, uint8_t arg)
{
    put(sink, opcode);
    put(sink, arg);
}

/* `cycles` cycles, at least 2: a three-cycle NOP zp when odd, then NOPs. Registers and flags
 * are kept, which the kernel's PHP relies on. */
static void delay(emit_t *sink, unsigned cycles)
{
    if (cycles & 1u) {
        put2(sink, OP_NOPZ, 0);
        cycles -= 3;
    }
    for (; cycles; cycles -= 2)
        put(sink, OP_NOP);
}

/* Ten cycles: JMP to the bank's exit, whose select maps the next bank, whose JMP $1000 lands
 * on the rest of the line. */
static void hand_over(emit_t *sink)
{
    put(sink, OP_JMP);
    put(sink, (uint8_t)(FN_K36_EXIT & 0xFF));
    put(sink, (uint8_t)(FN_K36_EXIT >> 8));
    sink->bank++;
    sink->buf = sink->banks[sink->bank];
    sink->pos = 0;
}

/* KERNEL_1: pairs 1 3 5 8 10 12 13 15 17 of this line, and the next line's pair 0 and BIT0
 * loaded for KERNEL_2. `set_sp` resets S to ENAM1 for the PHA/PHP that follow; otherwise the
 * same five cycles are free. */
static void kern1(emit_t *sink, const line_t *line, const line_t *next, bool set_sp)
{
    uint8_t bit = next ? next->bit0 : 0, nxt = next ? next->pairs[0] : 0;

    put2(sink, OP_STA, RESP0);               /* @1  */
    put2(sink, OP_STA, HMOVE);               /* @4  one cycle late */
    if (set_sp) {
        put2(sink, OP_LDX, ENAM1);
        put(sink, OP_TXS);
        put2(sink, OP_LDA, line->pairs[1]);
        put2(sink, OP_STAX, (uint8_t)(GRP0 - ENAM1));
    } else {
        put2(sink, OP_NOPZ, 0);
        put(sink, OP_NOP);
        put2(sink, OP_LDA, line->pairs[1]);
        put2(sink, OP_STA, GRP0);
    }                                        /* @14 */
    put2(sink, OP_LDX, (uint8_t)(LEFT74_8 | bit));
    put2(sink, OP_LDY, line->pairs[10]);
    put2(sink, OP_LDA, line->pairs[8]);
    put2(sink, OP_STA, GRP1);                /* @23 */
    put2(sink, OP_STA, RESP0);               /* @26 */
    put2(sink, OP_LDA, line->pairs[3]);
    put2(sink, OP_STA, GRP0);                /* @31 */
    put2(sink, OP_LDA, line->pairs[5]);
    put2(sink, OP_STA, GRP0);                /* @36 */
    put2(sink, OP_STX, HMP1);                /* @39 */
    put2(sink, OP_LDA, line->pairs[13]);
    put2(sink, OP_STA, GRP0);                /* @44 */
    put2(sink, OP_LDA, line->pairs[12]);
    put2(sink, OP_STY, GRP1);                /* @49 */
    put2(sink, OP_STA, RESP0);               /* @52 */
    put2(sink, OP_STA, GRP1);                /* @55 */
    put2(sink, OP_STA, RESP0);               /* @58 */
    put2(sink, OP_LDA, line->pairs[15]);
    put2(sink, OP_STAX, (uint8_t)(GRP0 - LEFT74_8 - bit)); /* @64 */
    put2(sink, OP_LDA, line->pairs[17]);
    put2(sink, OP_STA, GRP0);                /* @69 */
    put2(sink, OP_LDA, nxt);
    put2(sink, OP_STA, HMOVE);               /* @74 */
}

/* KERNEL_2: pairs 0 2 4 6 7 9 11 14 16, M0 or M1 (`use_m1`) taking BIT0 from X. PHA clears
 * the missile when pair 16 is zero, PHP (Z clear) otherwise: both one byte, so the layout
 * stays. */
static void kern2(emit_t *sink, const line_t *line, bool use_m1)
{
    put2(sink, OP_STA, RESP0);               /* @1  */
    put2(sink, OP_STA, GRP0);                /* @4  pair 0, loaded by KERNEL_1 */
    put2(sink, OP_STX, use_m1 ? ENAM1 : ENAM0); /* @7  */
    put2(sink, OP_LDA, line->pairs[7]);
    put2(sink, OP_STA, GRP1);                /* @12 */
    put2(sink, OP_LDY, line->pairs[2]);
    put2(sink, OP_LDX, RIGHT_8);
    put2(sink, OP_LDA, line->morph);
    put2(sink, OP_STX, HMP1);                /* @21 */
    put2(sink, OP_LDX, line->pairs[4]);
    put2(sink, OP_STA, GRP0);                /* @26 */
    put2(sink, OP_STA, RESP0);               /* @29 */
    put2(sink, OP_STY, GRP0);                /* @32 */
    put2(sink, OP_STX, GRP0);                /* @35 */
    put2(sink, OP_LDA, line->pairs[6]);
    put2(sink, OP_STA, GRP0);                /* @40 */
    put2(sink, OP_LDX, line->pairs[14]);
    put2(sink, OP_LDA, line->pairs[9]);
    put2(sink, OP_STA, GRP1);                /* @47 */
    put2(sink, OP_LDA, line->pairs[11]);
    put2(sink, OP_STA, GRP1);                /* @52 */
    put2(sink, OP_STA, RESP0);               /* @55 */
    put2(sink, OP_STX, GRP0);                /* @58 */
    put2(sink, OP_STA, RESP0);               /* @61 */
    put2(sink, OP_LDA, line->pairs[16]);
    put2(sink, OP_STA, GRP0);                /* @66 */
    put(sink, line->pairs[16] ? OP_PHP : OP_PHA); /* @69 */
    delay(sink, 5);                          /* @74 */
}

/* A row is KERNEL_A (KERNEL_1 first) on one parity and KERNEL_B on the other, alternating
 * down the screen, so every character is drawn on every other frame. */
static bool kind_a(uint8_t row, uint8_t par)
{
    return ((row + par) & 1u) == 0;
}

static void row_lines(emit_t *sink, const k36_t *model, uint8_t row, uint8_t par)
{
    line_t lines[K36_LINES];
    bool is_a = kind_a(row, par);
    unsigned idx;

    for (idx = 0; idx < K36_LINES; idx++)
        line_ops(model, model->text[row], idx, &lines[idx]);
    for (idx = 0; idx < K36_LINES; idx++) {
        bool is_k1 = is_a ? !(idx & 1u) : (idx & 1u);
        const line_t *next = (idx + 1 < K36_LINES) ? &lines[idx + 1] : NULL;

        if (is_k1)
            kern1(sink, &lines[idx], next, (idx & 3u) == (is_a ? 0u : 3u));
        else
            kern2(sink, &lines[idx], (idx & 3u) == (is_a ? 1u : 0u));
    }
}

static uint8_t bg(const k36_t *model, uint8_t row)
{
    if (row == model->band)
        return model->band_col;
    return (row == model->bar) ? model->bar_col : model->bg_col[row];
}

/* Nineteen cycles: row `row`'s playfield. PF1 and PF2 come from zero page on the band row and
 * from the bank's zeros elsewhere; PF0 widens the border on the band row so its ends are
 * masked too. Only operands differ, so the layout is the same for every row. */
static void playfield(emit_t *sink, const k36_t *model, uint8_t row)
{
    uint16_t addr = (row == model->band) ? model->band_zp : FN_K36_ZERO;

    put2(sink, OP_LDA, (row == model->band) ? BANDEND : BORDER);
    put2(sink, OP_STA, PF0);
    put(sink, OP_LDAA);
    put(sink, (uint8_t)(addr & 0xFF));
    put(sink, (uint8_t)(addr >> 8));
    put2(sink, OP_STA, PF1);
    put(sink, OP_LDAA);
    put(sink, (uint8_t)((addr + 1) & 0xFF));
    put(sink, (uint8_t)((addr + 1) >> 8));
    put2(sink, OP_STA, PF2);
}

/* The two lines between rows: the row's last, blank, then the next row's set-up. Each row's
 * background covers its own fourteen lines: the set-up line above it, its twelve, and the
 * blank line below. */
static void changeover(emit_t *sink, const k36_t *model, uint8_t row, uint8_t par)
{
    bool is_a = kind_a(row, par), hand = (row & 1u) != 0;
    uint8_t next_row = (uint8_t)(row + 1);

    put2(sink, OP_STA, RESP0);               /* @1  */
    if (is_a)
        put2(sink, OP_STA, HMOVE);           /* @4  */
    put2(sink, OP_LDA, 0);
    put2(sink, OP_STA, GRP0);
    put2(sink, OP_STA, GRP1);
    put2(sink, OP_LDA, bg(model, row));
    put2(sink, OP_STA, COLUBK);
    put2(sink, OP_LDA, model->text_col[next_row]);
    put2(sink, OP_STA, COLUP0);
    put2(sink, OP_STA, COLUP1);
    if (is_a) {
        put2(sink, OP_LDX, ENAM1);           /* KERNEL_B's PHA/PHP start at ENAM1 */
        put(sink, OP_TXS);
    }
    put2(sink, OP_STA, WSYNC);

    put2(sink, OP_LDA, bg(model, next_row));
    put2(sink, OP_STA, COLUBK);              /* @5  */
    playfield(sink, model, next_row);        /* @24 */
    if (is_a) {
        line_t first;

        line_ops(model, model->text[next_row], 0, &first);
        delay(sink, hand ? 28 : 38);
        if (hand)
            hand_over(sink);                 /* @62 */
        put2(sink, OP_LDA, LEFT74_8);
        put2(sink, OP_STA, HMP1);            /* @67 */
        put2(sink, OP_LDA, first.pairs[0]);
        put2(sink, OP_LDX, (uint8_t)(LEFT74_8 | first.bit0));
        put2(sink, OP_STA, HMOVE);           /* @74 */
    } else {
        delay(sink, hand ? 35 : 45);
        if (hand)
            hand_over(sink);                 /* @69 */
        put2(sink, OP_LDX, RIGHT_8);
        put2(sink, OP_STX, HMP1);            /* @74 */
    }
}

/* After the last row: blank the players and missiles, and leave through FN_K36_EXIT. */
static void frame_exit(emit_t *sink, const k36_t *model, uint8_t par)
{
    uint8_t last = FN_K36_ROWS - 1;

    put2(sink, OP_STA, RESP0);
    if (kind_a(last, par))
        put2(sink, OP_STA, HMOVE);
    put2(sink, OP_LDA, 0);
    put2(sink, OP_STA, GRP0);
    put2(sink, OP_STA, GRP1);
    put2(sink, OP_STA, ENAM0);
    put2(sink, OP_STA, ENAM1);
    put2(sink, OP_STA, PF1);
    put2(sink, OP_STA, PF2);
    put2(sink, OP_LDA, BORDER);
    put2(sink, OP_STA, PF0);
    put2(sink, OP_LDA, bg(model, last));
    put2(sink, OP_STA, COLUBK);
    put(sink, OP_JMP);
    put(sink, (uint8_t)(FN_K36_EXIT & 0xFF));
    put(sink, (uint8_t)(FN_K36_EXIT >> 8));
}

/* The frame's first line, from any cycle: WSYNC, row 0's colors, and on a KERNEL_B parity
 * its first pair and the HMOVE KERNEL_1 would have made, so the first line starts on 74. */
static void frame_entry(emit_t *sink, const k36_t *model, uint8_t par)
{
    put2(sink, OP_STA, WSYNC);
    put2(sink, OP_LDA, bg(model, 0));
    put2(sink, OP_STA, COLUBK);              /* @5  */
    put2(sink, OP_LDA, model->text_col[0]);
    put2(sink, OP_STA, COLUP0);
    put2(sink, OP_STA, COLUP1);              /* @13 */
    playfield(sink, model, 0);               /* @32 */
    if (kind_a(0, par)) {
        delay(sink, 42);                     /* @74 */
    } else {
        line_t first;

        line_ops(model, model->text[0], 0, &first);
        put2(sink, OP_LDA, first.pairs[0]);
        put2(sink, OP_LDX, (uint8_t)(LEFT74_8 | first.bit0));
        delay(sink, 35);
        put2(sink, OP_STA, HMOVE);           /* @74 */
    }
}

/* Row `row`'s code and what follows it, the entry first for row 0. */
static void emit_unit(emit_t *sink, const k36_t *model, uint8_t row, uint8_t par)
{
    if (row == 0)
        frame_entry(sink, model, par);
    row_lines(sink, model, row, par);
    if (row + 1 < FN_K36_ROWS)
        changeover(sink, model, row, par);
    else
        frame_exit(sink, model, par);
}

static void emit_at(emit_t *sink, k36_code_t code, uint8_t par, uint8_t bank, uint16_t pos)
{
    sink->banks = &code[par * FN_K36_NBANK];
    sink->bank = bank;
    sink->buf = sink->banks[bank];
    sink->pos = pos;
}

/* The bank's zeros, its exit select and its entry jump: fixed for good, whatever the text. */
static void bank_stubs(k36_code_t code)
{
    unsigned par, idx;

    for (par = 0; par < 2; par++) {
        for (idx = 0; idx < FN_K36_NBANK; idx++) {
            uint8_t *buf = code[par * FN_K36_NBANK + idx];
            uint8_t sel = (idx + 1 < FN_K36_NBANK)
                              ? (uint8_t)(FN_K36_BANK0 + par * FN_K36_NBANK + idx + 1)
                              : (uint8_t)FN_K36_RET;
            uint16_t exit_at = FN_K36_EXIT - FN_WINDOW_BASE;
            uint16_t hot = (uint16_t)(FN_H_REGSEL + FN_HOT_BANK + sel);

            buf[FN_K36_ZERO - FN_WINDOW_BASE] = 0;
            buf[FN_K36_ZERO - FN_WINDOW_BASE + 1] = 0;

            buf[exit_at] = OP_STAA;
            buf[exit_at + 1] = (uint8_t)(hot & 0xFF);
            buf[exit_at + 2] = (uint8_t)(hot >> 8);
            buf[exit_at + 3] = OP_JMP;
            buf[exit_at + 4] = (uint8_t)(FN_WINDOW_BASE & 0xFF);
            buf[exit_at + 5] = (uint8_t)(FN_WINDOW_BASE >> 8);
        }
    }
}

static uint8_t find_bar(const k36_t *model)
{
    int row;

    for (row = FN_K36_ROWS - 1; row >= K36_BAR_ROW0; row--)
        if (model->text[row][0] == '>')
            return (uint8_t)row;
    return 0xFF;
}

void k36_init(k36_t *model, k36_code_t code)
{
    unsigned par, row;
    emit_t sink;

    memset(model->text, ' ', sizeof model->text);
    memset(model->text_col, K36_COL_TEXT, sizeof model->text_col);
    memset(model->bg_col, K36_COL_BG, sizeof model->bg_col);
    model->bg_col[0] = K36_COL_BAR;
    model->bar = 0xFF;
    model->bar_col = K36_COL_BAR;
    model->band = 0xFF;
    model->band_zp = 0;
    model->band_col = 0;
    model->dirty = 0;
    model->stale = 0;
    memset(model->user, 0, sizeof model->user);
    memset(model->loaded, 0, sizeof model->loaded);
    model->grid_w = 0;
    model->grid_h = 0;
    memset(code, 0, sizeof(k36_code_t));
    bank_stubs(code);
    for (par = 0; par < 2; par++) {
        emit_at(&sink, code, (uint8_t)par, 0, 0);
        for (row = 0; row < FN_K36_ROWS; row++) {
            model->ubank[par][row] = sink.bank;
            model->upos[par][row] = sink.pos;
            emit_unit(&sink, model, (uint8_t)row, (uint8_t)par);
        }
    }
}

static void mark(k36_t *model, uint8_t row)
{
    if (row < FN_K36_ROWS)
        model->dirty |= (uint16_t)(1u << row);
}

void k36_row(k36_t *model, uint8_t row, const uint8_t *text, uint8_t len, uint8_t color)
{
    unsigned idx;

    if (row >= FN_K36_ROWS)
        return;
    for (idx = 0; idx < FN_K36_COLS; idx++)
        model->text[row][idx] = (idx < len) ? text[idx] : (uint8_t)' ';
    if (color)
        model->text_col[row] = color;
    mark(model, row);
}

void k36_cell(k36_t *model, uint8_t row, uint8_t col, uint8_t chr)
{
    if (row >= FN_K36_ROWS || col >= FN_K36_COLS)
        return;
    model->text[row][col] = chr;
    mark(model, row);
}

void k36_path_row(k36_t *model, const uint8_t *path, uint16_t path_len, uint16_t src,
                  uint8_t row, uint8_t cnt)
{
    uint8_t line[FN_K36_COLS];
    unsigned count = 0;

    for (; count < cnt && count < FN_K36_COLS; count++) {
        unsigned from = src + count;
        line[count] = (from < path_len) ? path[from] : (uint8_t)' ';
    }
    k36_row(model, row, line, (uint8_t)count, 0);
}

void k36_band(k36_t *model, uint8_t row, uint8_t zpage, uint8_t color)
{
    if (row >= FN_K36_ROWS)
        row = 0xFF;
    if (row == model->band && zpage == model->band_zp && color == model->band_col)
        return;
    mark(model, model->band);
    mark(model, row);
    model->band = row;
    model->band_zp = zpage;
    model->band_col = color;
}

void k36_bg(k36_t *model, uint8_t row, uint8_t color)
{
    if (row == FN_K36_BAR) {
        model->bar_col = color;
        mark(model, model->bar);
    } else if (row < FN_K36_ROWS) {
        model->bg_col[row] = color;
        mark(model, row);
    }
}

void k36_glyphs(k36_t *model, uint8_t code, const uint8_t *data, unsigned count)
{
    unsigned chr;

    if (!data || code < FN_K36_USER)
        return;
    for (chr = code; chr <= 0xFFu && chr < code + count; chr++, data += FN_K36_GLYPHLEN) {
        unsigned idx = chr - FN_K36_USER;

        memcpy(model->user[idx], data, K36_LINES);
        model->loaded[idx >> 3] |= (uint8_t)(1u << (idx & 7u));
    }
    /* Any row may show the codes just loaded. */
    model->dirty = (uint16_t)((1u << FN_K36_ROWS) - 1u);
}

void k36_grid(k36_t *model, uint8_t width, uint8_t height)
{
    /* The bar comes and goes with the grid, so every row is looked at again */
    model->dirty = (uint16_t)((1u << FN_K36_ROWS) - 1);
    if (!width || !height) {
        model->grid_w = 0;
        model->grid_h = 0;
        return;
    }
    if ((unsigned)width * height > FN_K36_GRID_CELLS)
        height = (uint8_t)(FN_K36_GRID_CELLS / width);
    model->grid_w = width;
    model->grid_h = height;
    memset(model->grid, ' ', sizeof model->grid);
}

static uint8_t *grid_cell(k36_t *model, uint8_t row, uint8_t col)
{
    return &model->grid[(unsigned)row * model->grid_w + col];
}

void k36_grid_put(k36_t *model, uint8_t row, uint8_t col, const uint8_t *text, unsigned len)
{
    if (row >= model->grid_h || col >= model->grid_w || !text)
        return;
    if (len > (unsigned)(model->grid_w - col))
        len = model->grid_w - col;
    memcpy(grid_cell(model, row, col), text, len);
}

void k36_grid_fill(k36_t *model, uint8_t row, uint8_t col, unsigned count, uint8_t fill)
{
    unsigned first, cells = (unsigned)model->grid_w * model->grid_h;

    if (row >= model->grid_h || col >= model->grid_w)
        return;
    first = (unsigned)row * model->grid_w + col;
    if (count > cells - first)
        count = cells - first;
    memset(&model->grid[first], fill, count);
}

void k36_grid_scroll(k36_t *model, uint8_t top, uint8_t bottom, uint8_t lines,
                     enum fn_k36_scroll way, uint8_t fill)
{
    unsigned rows, width = model->grid_w;

    if (bottom >= model->grid_h)
        bottom = (uint8_t)(model->grid_h - 1);
    if (!model->grid_h || top > bottom || !lines)
        return;
    rows = (unsigned)(bottom - top) + 1;
    if (lines > rows)
        lines = (uint8_t)rows;
    if (way == FN_K36_SCROLL_DOWN) {
        memmove(grid_cell(model, (uint8_t)(top + lines), 0), grid_cell(model, top, 0),
                (rows - lines) * width);
        memset(grid_cell(model, top, 0), fill, (unsigned)lines * width);
    } else {
        memmove(grid_cell(model, top, 0), grid_cell(model, (uint8_t)(top + lines), 0),
                (rows - lines) * width);
        memset(grid_cell(model, (uint8_t)(bottom + 1 - lines), 0), fill, (unsigned)lines * width);
    }
}

void k36_grid_shift(k36_t *model, uint8_t row, uint8_t col, uint8_t count,
                    enum fn_k36_shift way, uint8_t fill)
{
    unsigned rest;
    uint8_t *cell;

    if (row >= model->grid_h || col >= model->grid_w || !count)
        return;
    rest = (unsigned)(model->grid_w - col);
    if (count > rest)
        count = (uint8_t)rest;
    cell = grid_cell(model, row, col);
    if (way == FN_K36_SHIFT_INSERT) {
        memmove(cell + count, cell, rest - count);
        memset(cell, fill, count);
    } else {
        memmove(cell, cell + count, rest - count);
        memset(cell + rest - count, fill, count);
    }
}

void k36_grid_view(k36_t *model, uint8_t row, uint8_t col, uint8_t cur_row, uint8_t cur_col,
                   uint8_t cursor)
{
    uint8_t line[FN_K36_COLS];
    unsigned line_row, idx;

    for (line_row = 0; line_row < FN_K36_ROWS; line_row++) {
        unsigned grid_row = row + line_row;
        for (idx = 0; idx < FN_K36_COLS; idx++) {
            unsigned grid_col = col + idx;
            line[idx] = (grid_row < model->grid_h && grid_col < model->grid_w)
                ? model->grid[grid_row * model->grid_w + grid_col] : (uint8_t)' ';
            if (cursor && grid_row == cur_row && grid_col == cur_col)
                line[idx] = cursor;
        }
        if (memcmp(model->text[line_row], line, FN_K36_COLS) != 0) {
            memcpy(model->text[line_row], line, FN_K36_COLS);
            mark(model, (uint8_t)line_row);
        }
    }
}

void k36_grid_blit(k36_t *model, uint8_t xform, uint16_t src, uint16_t dst, uint8_t cnt,
                   const uint8_t *path, uint16_t path_len)
{
    const uint8_t row = (uint8_t)(dst >> 8), col = (uint8_t)dst;

    switch (xform) {
    case FN_BLIT_TGRID:
        k36_grid(model, (uint8_t)src, (uint8_t)(src >> 8));
        break;
    case FN_BLIT_TPUT:
        if (path && src < path_len)
            k36_grid_put(model, row, col, path + src,
                         cnt < path_len - src ? cnt : (unsigned)(path_len - src));
        break;
    case FN_BLIT_TFILL:
        k36_grid_fill(model, row, col, src, cnt);
        break;
    case FN_BLIT_TSCROLL:
        k36_grid_scroll(model, (uint8_t)src, (uint8_t)(src >> 8), col,
                        row ? FN_K36_SCROLL_DOWN : FN_K36_SCROLL_UP, cnt);
        break;
    case FN_BLIT_TSHIFT:
        k36_grid_shift(model, row, col, (uint8_t)src,
                       (src >> 8) ? FN_K36_SHIFT_INSERT : FN_K36_SHIFT_DELETE, cnt);
        break;
    case FN_BLIT_TVIEW:
        k36_grid_view(model, (uint8_t)(src >> 8), (uint8_t)src, row, col, cnt);
        break;
    default:
        break;
    }
}

bool k36_build_step(k36_t *model, k36_code_t code)
{
    unsigned par, row;
    emit_t sink;

    if (model->dirty) {
        /* A grid's text is a client's own, so a '>' in it is not the bar */
        uint8_t bar = model->grid_w ? 0xFF : find_bar(model);

        if (bar != model->bar) {
            mark(model, model->bar);
            mark(model, bar);
            model->bar = bar;
        }
        /* A row's colors and first pair are also set by the changeover above it. */
        model->stale |= (uint16_t)(model->dirty | (model->dirty >> 1));
        model->dirty = 0;
    }
    for (row = 0; row < FN_K36_ROWS; row++)
        if (model->stale & (1u << row))
            break;
    if (row == FN_K36_ROWS)
        return false;
    for (par = 0; par < 2; par++) {
        emit_at(&sink, code, (uint8_t)par, model->ubank[par][row], model->upos[par][row]);
        emit_unit(&sink, model, (uint8_t)row, (uint8_t)par);
    }
    model->stale &= (uint16_t)~(1u << row);
    return model->stale != 0;
}

void k36_build(k36_t *model, k36_code_t code)
{
    while (k36_build_step(model, code))
        ;
}

uint16_t k36_row_lines(const k36_t *model, uint8_t row, uint8_t par, uint8_t *out)
{
    emit_t sink = { NULL, out, 0, 0 };

    row_lines(&sink, model, row, par);
    return sink.pos;
}
