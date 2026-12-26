/* test_k36.c -- the 36-column kernel generator.
 *
 * With K36_ROM set to Omegamatrix's "36 Char (20210226_B) Solid Color Rows.bin", every row's
 * twelve kernel lines, on both parities, must appear in his ROM byte for byte for his demo
 * text. Without it, the rest still runs: the layout fits its banks, every line is 76 cycles,
 * nothing but the hand-overs touches the control page, a partial rebuild equals a full one,
 * and the last bank of a parity can be entered alone for rows 12 and 13.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "fuji_mailbox.h"
#include "vcs_cart.h"
#include "vcs_k36.h"

static int fails;

static void fail(const char *what, int first, int second)
{
    fprintf(stderr, "FAIL: %s (%d, %d)\n", what, first, second);
    fails++;
}

/* His demo screen, from his RowGfxBuilder main.cpp. */
static const char demo[FN_K36_ROWS][FN_K36_COLS + 1] = {
    "                CLOUD        - SUN -",
    "                 CLOUD         / \\  ",
    "            ROOF                    ",
    "        ROOFROOFROOF                ",
    "      ROOFROOFROOFROOF              ",
    "    ROOFROOFROOFROOFROOF            ",
    "      W              W      BR  BR  ",
    "      A  WIN    WIN  A    BR AN A   ",
    "      L  DOW    DOW  L     AN CN    ",
    "      L              L      CHHCH   ",
    "      W     DDDD     W        T     ",
    "      A     OOOO     A        R     ",
    "      L     OOOO     L        E     ",
    "      LFLOORRRRRFLOORL        E     ",
};

static k36_code_t code, again;

static void set_demo(k36_t *model)
{
    int row;

    for (row = 0; row < FN_K36_ROWS; row++)
        k36_row(model, (uint8_t)row, (const uint8_t *)demo[row], FN_K36_COLS, 0);
}

static void against_rom(const k36_t *model, const char *path)
{
    static uint8_t rom[65536];
    uint8_t lines[1024];
    FILE *file = fopen(path, "rb");
    size_t got;
    int par, row;

    if (!file) {
        fail("cannot open K36_ROM", 0, 0);
        return;
    }
    got = fread(rom, 1, sizeof rom, file);
    fclose(file);
    for (par = 0; par < 2; par++)
        for (row = 0; row < FN_K36_ROWS; row++) {
            uint16_t len = k36_row_lines(model, (uint8_t)row, (uint8_t)par, lines);
            size_t offset;
            int found = 0;

            if (len != 6 * 57 + 6 * 56)
                fail("a row is not six KERNEL_1 and six KERNEL_2 lines", row, len);
            for (offset = 0; offset + len <= got && !found; offset++)
                found = memcmp(rom + offset, lines, len) == 0;
            if (!found)
                fail("row lines not in his ROM (parity, row)", par, row);
        }
}

/* Cycles and length of what the generator emits; 0 for an opcode it never should. */
static int op_len(uint8_t opcode)
{
    switch (opcode) {
    case 0x08: case 0x48: case 0x9A: case 0xEA: return 1;
    case 0x04: case 0x84: case 0x85: case 0x86: case 0x95: case 0xA0: case 0xA2: case 0xA9:
        return 2;
    case 0x4C: case 0x8D: case 0xAD: return 3;
    default: return 0;
    }
}

static int op_cycles(uint8_t opcode)
{
    switch (opcode) {
    case 0x9A: case 0xEA: case 0xA0: case 0xA2: case 0xA9: return 2;
    case 0x95: case 0x8D: case 0xAD: return 4;
    default: return 3;
    }
}

/* Follow one parity's frame to FN_K36_RET as the 6507 would: from its entry, or from the
 * start of bank `bank` on cycle `cyc` of a set-up line. Between two WSYNCs lie a set-up line
 * ending on cycle 74, twelve 76-cycle lines, and the start of the blank line, which must end
 * its WSYNC within the line. A whole frame's COLUBK stores are kept in order: two per row, the
 * line above it and the blank line below. */
static int band_reads;
static uint8_t backs[2][2 * FN_K36_ROWS];

static void walk_from(const k36_code_t code, int par, int bank, int cyc, int want_rows,
                      int want_stores)
{
    bool whole = bank == 0;
    int pos = 0, rows = 0, steps = 0, stores = 0;
    uint8_t acc = 0;

    for (;;) {
        const uint8_t *bytes = code[par * FN_K36_NBANK + bank];
        uint8_t opcode = bytes[pos];
        int len = op_len(opcode);

        if (!len) {
            fail("unexpected opcode (bank, pos)", bank, pos);
            return;
        }
        if (++steps > 100000) {
            fail("the frame never leaves", par, 0);
            return;
        }
        if (opcode == 0x85 && bytes[pos + 1] == 0x02) {         /* sta WSYNC */
            if (cyc >= 0) {
                int tail = cyc - 74 - 12 * 76;

                if (tail < 0 || tail + 3 > 76)
                    fail("a row's cycles are off (row, extra)", rows, tail);
                rows++;
            }
            cyc = 0;
            pos += 2;
            continue;
        }
        if (opcode == 0x8D) {                               /* the bank select */
            uint16_t addr = (uint16_t)(bytes[pos + 1] | (bytes[pos + 2] << 8));
            int sel = addr - (FN_H_REGSEL + FN_HOT_BANK);

            if (pos != FN_K36_EXIT - FN_WINDOW_BASE)
                fail("a control-page store outside the exit", bank, pos);
            cyc += 4;
            if (sel == FN_K36_RET) {
                int tail = cyc - 74 - 12 * 76;

                if (tail < 0 || tail > 76)
                    fail("the last row's cycles are off", rows, tail);
                rows++;
                break;
            }
            if (sel != FN_K36_BANK0 + par * FN_K36_NBANK + bank + 1)
                fail("a hand-over to the wrong bank", bank, sel);
            bank++;
            pos += 3;
            continue;
        }
        if (opcode == 0xAD) {                               /* a playfield load */
            uint16_t addr = (uint16_t)(bytes[pos + 1] | (bytes[pos + 2] << 8));

            if (addr < 0x100)
                band_reads++;
            else if (addr != FN_K36_ZERO && addr != FN_K36_ZERO + 1)
                fail("a load from neither the zeros nor zero page", bank, addr);
        }
        if (opcode == 0x4C) {
            uint16_t addr = (uint16_t)(bytes[pos + 1] | (bytes[pos + 2] << 8));

            if (addr != FN_K36_EXIT && addr != FN_WINDOW_BASE)
                fail("a jump elsewhere", bank, addr);
            pos = addr - FN_WINDOW_BASE;
            cyc += 3;
            continue;
        }
        if (opcode == 0xA9)                                 /* lda # */
            acc = bytes[pos + 1];
        if (opcode == 0x85 && bytes[pos + 1] == 0x09) {     /* sta COLUBK */
            if (whole && stores < 2 * FN_K36_ROWS)
                backs[par][stores] = acc;
            stores++;
        }
        if (pos + len > FN_K36_ZERO - FN_WINDOW_BASE)
            fail("code runs into the zeros (bank, pos)", bank, pos);
        cyc += op_cycles(opcode);
        pos += len;
    }
    if (rows != want_rows)
        fail("rows walked", par, rows);
    if (stores != want_stores)
        fail("COLUBK stores (parity, count)", par, stores);
}

static void walk(const k36_code_t code, int par)
{
    walk_from(code, par, 0, -1, FN_K36_ROWS, 2 * FN_K36_ROWS);
}

/* The last bank of a parity alone, as a client with its own picture above enters it
 * (fuji_mailbox.h): rows 12 and 13 lie in it whole, row 11 in the bank before, and from its
 * first byte the set-up line ends on cycle 74 for an entry on cycle 69 on the even parity
 * and 62 on the odd one. What is left of the frame is those two rows: row 12's blank line,
 * row 13's set-up line and its blank line store COLUBK. */
static void late(const k36_t *model)
{
    int par;

    for (par = 0; par < 2; par++) {
        const uint8_t *bytes = code[par * FN_K36_NBANK + FN_K36_NBANK - 1];
        int entry = par ? 62 : 69, lead = 0, pos = 0, row;

        for (row = FN_K36_ROWS - 2; row < FN_K36_ROWS; row++)
            if (model->ubank[par][row] != FN_K36_NBANK - 1)
                fail("a last row is not in the last bank (parity, row)", par, row);
        if (model->ubank[par][FN_K36_ROWS - 3] != FN_K36_NBANK - 2)
            fail("row 11 is not in the bank before the last (parity, bank)", par,
                 model->ubank[par][FN_K36_ROWS - 3]);
        while (pos < model->upos[par][FN_K36_ROWS - 2]) {
            int len = op_len(bytes[pos]);

            if (!len) {
                fail("unexpected opcode in the last bank's set-up (parity, pos)", par, pos);
                break;
            }
            lead += op_cycles(bytes[pos]);
            pos += len;
        }
        if (entry + lead != 74)
            fail("the last bank's set-up does not end on cycle 74 (parity, cycles)", par, lead);
        walk_from(code, par, FN_K36_NBANK - 1, entry, 2, 3);
    }
}

/* Both frames give every row the background `want` holds. */
static void check_backs(const uint8_t *want)
{
    int par, idx;

    for (par = 0; par < 2; par++) {
        walk(code, par);
        for (idx = 0; idx < 2 * FN_K36_ROWS; idx++)
            if (backs[par][idx] != want[idx / 2])
                fail("a row's background (row, color)", idx / 2, backs[par][idx]);
    }
}

/* One row's kernel lines with `chr` in column 3, a pair the kernel shifts. */
static uint16_t lines_with(uint8_t chr, uint8_t *out)
{
    static k36_t model;
    static k36_code_t scratch;
    uint8_t text[FN_K36_COLS];

    k36_init(&model, scratch);
    memset(text, ' ', sizeof text);
    text[3] = chr;
    k36_row(&model, 1, text, FN_K36_COLS, 0);
    return k36_row_lines(&model, 1, 0, out);
}

/* The suits are four glyphs of their own; other control codes still draw '?'. */
static void suits(void)
{
    static uint8_t ask[1024], got[1024], prev[1024];
    uint16_t len = lines_with('?', ask);
    uint8_t chr;

    for (chr = FN_K36_HEART; chr <= FN_K36_SPADE; chr++) {
        if (lines_with(chr, got) != len || !memcmp(got, ask, len))
            fail("a suit draws as '?'", chr, 0);
        if (chr > FN_K36_HEART && !memcmp(got, prev, len))
            fail("two suits draw alike", chr, 0);
        memcpy(prev, got, len);
    }
    if (lines_with(0x07, got) != len || memcmp(got, ask, len))
        fail("a control code that is not a suit", 0x07, 0);
}

/* One row's kernel lines with `first` and `second` in columns `col` and `col` + 1, codes
 * FN_K36_USER and FN_K36_USER + 1 loaded first as `layer` and `other` on every line. */
static uint16_t glyph_lines(unsigned col, uint8_t first, uint8_t second, uint8_t layer,
                            uint8_t other, uint8_t *out)
{
    static k36_t model;
    static k36_code_t scratch;
    uint8_t text[FN_K36_COLS], data[2][FN_K36_GLYPHLEN];

    k36_init(&model, scratch);
    memset(data[0], layer, FN_K36_GLYPHLEN);
    memset(data[1], other, FN_K36_GLYPHLEN);
    k36_glyphs(&model, FN_K36_USER, &data[0][0], 2);
    memset(text, ' ', sizeof text);
    text[col] = first;
    text[col + 1] = second;
    k36_row(&model, 1, text, FN_K36_COLS, 0);
    return k36_row_lines(&model, 1, 0, out);
}

/* Client glyphs: a layer that copies a font character's pixels draws exactly that character,
 * in either column of every pair, pair 0's missile pixel included; a pair is the XOR of its
 * two columns; the pixel between them is drawn; codes nobody loaded still draw '?'. */
static void glyphs(void)
{
    static uint8_t want[1024], got[1024], blank[1024];
    uint8_t data[3][FN_K36_GLYPHLEN];
    unsigned pair, idx;
    uint16_t len;

    /* '|' is one pixel in the middle of its cell on every line: layer 0x20 even, 0x02 odd. */
    for (pair = 0; pair < 18; pair++) {
        unsigned col = 2 * pair;

        len = glyph_lines(col, '|', ' ', 0, 0, want);
        if (glyph_lines(col, FN_K36_USER, ' ', 0x20, 0, got) != len || memcmp(got, want, len))
            fail("a glyph in the even column of a pair (pair)", (int)pair, 0);
        len = glyph_lines(col, ' ', '|', 0, 0, want);
        if (glyph_lines(col, ' ', FN_K36_USER, 0x02, 0, got) != len || memcmp(got, want, len))
            fail("a glyph in the odd column of a pair (pair)", (int)pair, 0);
        len = glyph_lines(col, '|', '|', 0, 0, want);
        if (glyph_lines(col, FN_K36_USER, '|', 0x22 ^ 0x02, 0, got) != len ||
            memcmp(got, want, len))
            fail("a glyph and a font character in one pair (pair)", (int)pair, 0);
        if (glyph_lines(col, FN_K36_USER, FN_K36_USER + 1, 0x7F, 0x5D, got) != len ||
            memcmp(got, want, len))
            fail("a pair is not the XOR of its two glyphs (pair)", (int)pair, 0);
    }

    /* The pixel between the columns, alone: its operand byte where a blank row has 0, on the
     * six lines of the twelve that draw the pair on this parity. */
    len = glyph_lines(2, ' ', ' ', 0, 0, blank);
    for (pair = 1; pair < 18; pair++) {
        uint8_t byte = (pair == 1 || pair == 3 || pair == 5 || pair == 13 || pair == 15 ||
                        pair == 17) ? 0x08 : 0x10;
        int diffs = 0;

        if (pair == 2 || pair == 16)
            continue;           /* MORPH and the PHA/PHP also change; covered above */
        glyph_lines(2 * pair, FN_K36_USER, ' ', 0x08, 0, got);
        for (idx = 0; idx < len; idx++)
            if (got[idx] != blank[idx]) {
                diffs++;
                if (got[idx] != byte)
                    fail("the pixel between a pair's columns (pair, byte)", (int)pair, got[idx]);
            }
        if (diffs != FN_K36_GLYPHLEN / 2)
            fail("the pixel between a pair's columns: operands (pair, count)", (int)pair, diffs);
    }

    /* Nothing loaded: '?', as before. Loads below FN_K36_USER or past 0xFF go nowhere. */
    len = lines_with('?', want);
    if (lines_with(FN_K36_USER, got) != len || memcmp(got, want, len))
        fail("an unloaded client code does not draw '?'", FN_K36_USER, 0);
    {
        static k36_t model;
        static k36_code_t scratch;

        k36_init(&model, scratch);
        memset(data, 0x55, sizeof data);
        k36_glyphs(&model, 0x7F, &data[0][0], 2);
        k36_glyphs(&model, 0xFE, &data[0][0], 3);
        k36_glyphs(&model, 0x90, NULL, 1);
        for (idx = 0; idx < sizeof model.loaded; idx++)
            if (model.loaded[idx] != ((idx == sizeof model.loaded - 1) ? 0xC0 : 0))
                fail("glyphs loaded outside FN_K36_USER-0xFF (byte, mask)", (int)idx,
                     model.loaded[idx]);
    }
}

/* The text grid, against a plain array doing the same by hand. */
static uint8_t grid_ref[24][80];

static int grid_matches(const k36_t *model)
{
    return model->grid_w == 80 && model->grid_h == 24 &&
           memcmp(model->grid, grid_ref, sizeof grid_ref) == 0;
}

static void grid_pattern(k36_t *model)
{
    unsigned row, col;

    for (row = 0; row < 24; row++)
        for (col = 0; col < 80; col++)
            grid_ref[row][col] = (uint8_t)('A' + (row * 7 + col) % 26);
    memcpy(model->grid, grid_ref, sizeof grid_ref);
}

static void grid(void)
{
    static k36_t model;
    static k36_code_t scratch;
    unsigned row, col;

    k36_init(&model, scratch);
    if (model.grid_w || model.grid_h)
        fail("a grid before FN_BLIT_TGRID (width, height)", model.grid_w, model.grid_h);
    k36_grid(&model, 100, 30);
    if (model.grid_w != 100 || model.grid_h != FN_K36_GRID_CELLS / 100)
        fail("a grid past FN_K36_GRID_CELLS is not cut (width, height)", model.grid_w,
             model.grid_h);
    k36_grid(&model, 80, 24);
    memset(grid_ref, ' ', sizeof grid_ref);
    if (!grid_matches(&model))
        fail("a new grid is not 80 x 24 spaces", model.grid_w, model.grid_h);

    /* A run is cut at its row's end; a cell off the grid takes nothing. */
    k36_grid_put(&model, 1, 77, (const uint8_t *)"HELLO", 5);
    memcpy(&grid_ref[1][77], "HEL", 3);
    k36_grid_put(&model, 24, 0, (const uint8_t *)"X", 1);
    k36_grid_put(&model, 0, 80, (const uint8_t *)"X", 1);
    if (!grid_matches(&model))
        fail("a run at the end of a row", 0, 0);

    /* A fill goes on from row to row, and stops at the grid's end. */
    k36_grid_fill(&model, 0, 78, 5, 'x');
    grid_ref[0][78] = grid_ref[0][79] = grid_ref[1][0] = grid_ref[1][1] = grid_ref[1][2] = 'x';
    k36_grid_fill(&model, 23, 70, 500, '-');
    memset(&grid_ref[23][70], '-', 10);
    if (!grid_matches(&model))
        fail("a fill across rows, and one past the end", 0, 0);

    /* Scrolling a band of rows, both ways, and by more than the band. */
    grid_pattern(&model);
    k36_grid_scroll(&model, 2, 5, 1, FN_K36_SCROLL_UP, ' ');
    memmove(grid_ref[2], grid_ref[3], 3 * 80);
    memset(grid_ref[5], ' ', 80);
    if (!grid_matches(&model))
        fail("a band scrolled up a line", 0, 0);
    k36_grid_scroll(&model, 10, 23, 3, FN_K36_SCROLL_DOWN, '.');
    memmove(grid_ref[13], grid_ref[10], 11 * 80);
    memset(grid_ref[10], '.', 3 * 80);
    if (!grid_matches(&model))
        fail("a band scrolled down three lines", 0, 0);
    k36_grid_scroll(&model, 20, 200, 9, FN_K36_SCROLL_UP, '#');
    memset(grid_ref[20], '#', 4 * 80);
    if (!grid_matches(&model))
        fail("a scroll past the band's rows, its bottom past the grid's", 0, 0);

    /* Inserting and deleting within a row; the rest of the row moves, no other row. */
    grid_pattern(&model);
    k36_grid_shift(&model, 3, 10, 2, FN_K36_SHIFT_INSERT, ' ');
    memmove(&grid_ref[3][12], &grid_ref[3][10], 68);
    grid_ref[3][10] = grid_ref[3][11] = ' ';
    k36_grid_shift(&model, 4, 75, 9, FN_K36_SHIFT_DELETE, '*');
    memset(&grid_ref[4][75], '*', 5);
    k36_grid_shift(&model, 5, 0, 3, FN_K36_SHIFT_DELETE, ' ');
    memmove(&grid_ref[5][0], &grid_ref[5][3], 77);
    memset(&grid_ref[5][77], ' ', 3);
    if (!grid_matches(&model))
        fail("a row's cells inserted and deleted", 0, 0);

    /* The window: the grid where it lies on it, spaces past it, the cursor over its cell, and
     * only the rows that changed marked for a rebuild. */
    grid_pattern(&model);
    model.dirty = 0;
    k36_grid_view(&model, 10, 44, 23, 79, '_');
    for (row = 0; row < FN_K36_ROWS; row++)
        for (col = 0; col < FN_K36_COLS; col++) {
            uint8_t want = grid_ref[10 + row][44 + col];
            if (row == 13 && col == 35)
                want = '_';
            if (model.text[row][col] != want)
                fail("the window at row 10, column 44 (row, col)", (int)row, (int)col);
        }
    if (model.dirty != (1u << FN_K36_ROWS) - 1)
        fail("a new window does not mark every row (dirty)", model.dirty, 0);
    model.dirty = 0;
    k36_grid_view(&model, 10, 44, 23, 79, '_');
    if (model.dirty)
        fail("the same window marks rows again (dirty)", model.dirty, 0);
    model.grid[12 * 80 + 50] = '!';
    k36_grid_view(&model, 10, 44, 23, 78, '_');
    if (model.dirty != ((1u << 2) | (1u << 13)))
        fail("a changed cell and a moved cursor mark their rows only (dirty)", model.dirty, 0);
    k36_grid_view(&model, 20, 70, 0, 0, 0);
    if (model.text[3][9] != grid_ref[23][79] || model.text[3][10] != ' ' ||
        model.text[4][0] != ' ')
        fail("cells past the grid are not spaces", model.text[3][10], model.text[4][0]);

    /* A '>' in a grid's text is not the selection bar. */
    k36_grid_view(&model, 0, 0, 0, 0, 0);
    model.text[9][0] = '>';
    k36_build(&model, scratch);
    if (model.bar != 0xFF)
        fail("a grid's '>' moved the bar (row)", model.bar, 0);
    k36_grid(&model, 0, 0);
    k36_build(&model, scratch);
    if (model.bar != 9)
        fail("with the grid off the bar is back (row)", model.bar, 0);
}

/* A rebuild a row at a time, with new text arriving between rows (a blit the cart took),
 * leaves the code a whole rebuild of the final text would. */
static void steps(void)
{
    static k36_t step_model, whole_model;
    static k36_code_t step_code, whole_code;
    unsigned taken = 0;

    k36_init(&step_model, step_code);
    k36_init(&whole_model, whole_code);
    set_demo(&step_model);
    set_demo(&whole_model);
    step_model.dirty = whole_model.dirty = (uint16_t)((1u << FN_K36_ROWS) - 1);
    while (k36_build_step(&step_model, step_code)) {
        if (++taken == 3) {
            k36_cell(&step_model, 1, 4, '>');
            k36_row(&step_model, 12, (const uint8_t *)"a row written mid-rebuild", 25, 0x46);
        }
    }
    if (taken < 13)
        fail("a full rebuild took too few steps (steps)", (int)taken, 0);
    if (k36_build_step(&step_model, step_code))
        fail("a step with nothing owed says more is owed", 0, 0);
    k36_cell(&whole_model, 1, 4, '>');
    k36_row(&whole_model, 12, (const uint8_t *)"a row written mid-rebuild", 25, 0x46);
    k36_build(&whole_model, whole_code);
    if (memcmp(step_code, whole_code, sizeof step_code) != 0)
        fail("an interrupted rebuild differs from a whole one", 0, 0);
}

/* FN_BLIT_K36GLYPH's source: below $1800 from the named bank, above it from the fixed half,
 * never across either half's end. */
static void image_at(void)
{
    static uint8_t image[4 * FN_BANK_SIZE];
    static vcs_mem_t mem;

    mem.image = image;
    mem.image_size = sizeof image;
    if (vcs_image_at(&mem, 2, 0x1234, 12) != image + 2 * FN_BANK_SIZE + 0x234)
        fail("a table in bank 2", 0, 0);
    if (vcs_image_at(&mem, 2, 0xF234, 12) != image + 2 * FN_BANK_SIZE + 0x234)
        fail("a table at a mirror address", 0, 0);
    if (vcs_image_at(&mem, 0, 0x1C00, 12) != image + 3 * FN_BANK_SIZE + 0x400)
        fail("a table in the fixed half", 0, 0);
    if (vcs_image_at(&mem, 3, 0x1000, 12))
        fail("the fixed half named as a bank", 0, 0);
    if (vcs_image_at(&mem, 1, 0x17F8, 12) || vcs_image_at(&mem, 1, 0x1FF8, 12))
        fail("a table that runs off its half", 0, 0);
    mem.image = NULL;
    if (vcs_image_at(&mem, 0, 0x1000, 12))
        fail("no image", 0, 0);
}

/* The banks as core1 maps them: the kernel's only while it is on, and FN_K36_RET back to the
 * client's own. */
static void banks(void)
{
    static uint8_t image[8 * FN_BANK_SIZE];
    static vcs_mem_t mem;
    uint8_t *kern = &code[0][0];

    mem.image = image;
    mem.image_size = sizeof image;
    vcs_set_bank(&mem, FN_K36_BANK0);
    if (mem.lowbank)
        fail("a kernel bank maps while the kernel is off", 0, 0);
    vcs_set_bank(&mem, 2);
    mem.k36 = kern;
    vcs_set_bank(&mem, FN_K36_BANK0 + FN_K36_NBANK + 1);
    if (mem.lowbank != kern + (FN_K36_NBANK + 1) * FN_BANK_SIZE || mem.bank != 2)
        fail("the odd frame's second bank", mem.bank, 0);
    vcs_set_bank(&mem, FN_K36_RET);
    if (mem.lowbank != image + 2 * FN_BANK_SIZE || mem.bank != 2)
        fail("FN_K36_RET does not map the client's bank back", mem.bank, 0);
    vcs_set_bank(&mem, 4);
    if (mem.lowbank != image + 4 * FN_BANK_SIZE)
        fail("a client bank while the kernel is on", 4, 0);
    if (FN_K36_BANK0 + 2 * FN_K36_NBANK - 1 > FN_HOT_BANK_LAST - FN_HOT_BANK)
        fail("the kernel's banks are past the decodable ones", 0, 0);
}

int main(void)
{
    static k36_t model, again_model;
    const char *rom = getenv("K36_ROM");
    int par;

    k36_init(&model, code);
    set_demo(&model);
    k36_build(&model, code);

    if (rom)
        against_rom(&model, rom);
    else
        printf("  (K36_ROM not set: his ROM not compared)\n");

    for (par = 0; par < 2; par++)
        walk(code, par);
    late(&model);
    banks();
    suits();
    glyphs();
    grid();
    steps();
    image_at();

    /* A partial rebuild leaves what a whole one would: change two rows, move the bar. */
    k36_row(&model, 5, (const uint8_t *)">lower case and digits 0123456789", 33, 0x1E);
    k36_cell(&model, 9, 0, '>');
    k36_build(&model, code);

    k36_init(&again_model, again);
    set_demo(&again_model);
    k36_row(&again_model, 5, (const uint8_t *)">lower case and digits 0123456789", 33, 0x1E);
    k36_cell(&again_model, 9, 0, '>');
    again_model.dirty = (uint16_t)((1u << FN_K36_ROWS) - 1);
    k36_build(&again_model, again);
    if (model.bar != 9 || again_model.bar != 9)
        fail("the bar is not on the lowest '>'", model.bar, again_model.bar);
    if (memcmp(code, again, sizeof code) != 0)
        fail("a partial rebuild differs from a full one", 0, 0);

    for (par = 0; par < 2; par++)
        walk(code, par);

    /* The band: its row reads zero page, both playfield registers, on both parities. */
    band_reads = 0;
    k36_band(&model, 5, 0x9F, 0xC8);
    k36_build(&model, code);
    for (par = 0; par < 2; par++)
        walk(code, par);
    if (band_reads != 4)
        fail("the band row's playfield loads (count)", band_reads, 0);
    k36_band(&model, 0xFF, 0, 0);
    k36_build(&model, code);
    band_reads = 0;
    for (par = 0; par < 2; par++)
        walk(code, par);
    if (band_reads != 0)
        fail("a band left behind", band_reads, 0);

    /* Backgrounds: until a client sets one, row 0 and the bar are blue and the rest black, as
     * before FN_BLIT_K36BG. */
    {
        uint8_t want[FN_K36_ROWS];
        int row;

        for (row = 0; row < FN_K36_ROWS; row++)
            want[row] = (row == 0 || row == model.bar) ? K36_COL_BAR : K36_COL_BG;
        check_backs(want);

        /* Felt in two greens and a red bar, set row by row, built partially and whole. */
        for (row = 0; row < FN_K36_ROWS; row++)
            k36_bg(&model, (uint8_t)row, (row & 1) ? 0xC6 : 0xC4);
        k36_bg(&model, FN_K36_BAR, 0x44);
        k36_bg(&model, FN_K36_ROWS, 0x12);
        k36_build(&model, code);
        for (row = 0; row < FN_K36_ROWS; row++)
            want[row] = (row == model.bar) ? 0x44 : ((row & 1) ? 0xC6 : 0xC4);
        check_backs(want);

        for (row = 0; row < FN_K36_ROWS; row++)
            k36_bg(&again_model, (uint8_t)row, (row & 1) ? 0xC6 : 0xC4);
        k36_bg(&again_model, FN_K36_BAR, 0x44);
        again_model.dirty = (uint16_t)((1u << FN_K36_ROWS) - 1);
        k36_build(&again_model, again);
        if (memcmp(code, again, sizeof code) != 0)
            fail("a partial rebuild of the backgrounds differs from a whole one", 0, 0);

        /* The bar's color follows the '>'. */
        k36_cell(&model, 9, 0, ' ');
        k36_build(&model, code);
        want[9] = (9 & 1) ? 0xC6 : 0xC4;
        want[model.bar] = 0x44;
        check_backs(want);
    }

    if (fails)
        return 1;
    printf("test_k36: ok\n");
    return 0;
}
