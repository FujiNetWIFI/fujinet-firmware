// Streaming GIF decoder (first frame only). Rows are those of the LOGICAL screen;
// pixels outside the frame rect and transparent pixels are black.
#include "GIFDecoder.h"

#include "ImageLimits.h"
#include "ImageMemory.h"
#include "global_types.h"

#include <cstring>

namespace {
struct LzwTables {
    uint16_t prefix[4096];
    uint8_t suffix[4096];
    uint8_t stack[4096];
};

struct GIFState {
    ImageReader *rd;
    RowSink *sink;
    int screenW, screenH;
    int frameX, frameY, frameW, frameH;
    bool interlaced;
    int transparent;  // -1 none
    uint8_t pal[768];
    int palCount;
    uint8_t *idxRow;   // one frame row of indices
    uint8_t *rgbRow;   // one logical-screen row
    uint8_t *idxFull;  // interlaced: frameW*frameH indices
    int emitY;         // next logical row to emit (non-interlaced)
    int rowFill;       // pixels in idxRow
    int frameRow;      // frame rows decoded so far
    IMAGE_ERROR err;
    uint8_t blkLen;    // remaining bytes in the current sub-block
    bool blkEnd;       // terminator seen
};

int sub_block_byte(GIFState &gs)
{
    while (gs.blkLen == 0) {
        if (gs.blkEnd) return -1;
        int len = gs.rd->get();
        if (len < 0) return -2;
        if (len == 0) { gs.blkEnd = true; return -1; }
        gs.blkLen = static_cast<uint8_t>(len);
    }
    gs.blkLen--;
    return gs.rd->get();
}

void black_rows(GIFState &gs, int upTo)
{
    memset(gs.rgbRow, 0, static_cast<size_t>(gs.screenW) * 3);
    while (gs.err == IMAGE_ERROR::NONE && gs.emitY < upTo) gs.err = gs.sink->row(gs.emitY++, gs.rgbRow);
}

void emit_frame_row(GIFState &gs, const uint8_t *idx, int logicalY)
{
    // logicalY is the screen row for this frame row
    memset(gs.rgbRow, 0, static_cast<size_t>(gs.screenW) * 3);
    for (int px = 0; px < gs.frameW; px++) {
        int sx = gs.frameX + px;
        if (sx < 0 || sx >= gs.screenW) continue;
        int val = idx[px];
        if (val == gs.transparent || val >= gs.palCount) continue;
        memcpy(gs.rgbRow + sx * 3, gs.pal + val * 3, 3);
    }
    gs.err = gs.sink->row(logicalY, gs.rgbRow);
}

int interlace_row(int pos, int height)
{
    // map the pos-th stored row to its frame row
    int passRows[4] = {(height + 7) / 8, (height + 3) / 8, (height + 1) / 4, height / 2};
    static const int start[4] = {0, 4, 2, 1}, step[4] = {8, 8, 4, 2};
    for (int pass = 0; pass < 4; pass++) {
        if (pos < passRows[pass]) return start[pass] + pos * step[pass];
        pos -= passRows[pass];
    }
    return height - 1;
}

void pixel_out(GIFState &gs, uint8_t val)
{
    gs.idxRow[gs.rowFill++] = val;
    if (gs.rowFill < gs.frameW) return;
    gs.rowFill = 0;
    if (gs.frameRow >= gs.frameH) return;
    if (gs.interlaced) {
        int destRow = interlace_row(gs.frameRow, gs.frameH);
        memcpy(gs.idxFull + static_cast<size_t>(destRow) * gs.frameW, gs.idxRow, gs.frameW);
    } else {
        int logicalY = gs.frameY + gs.frameRow;
        if (logicalY >= 0 && logicalY < gs.screenH) {
            black_rows(gs, logicalY);
            if (gs.err == IMAGE_ERROR::NONE && gs.emitY == logicalY) {
                emit_frame_row(gs, gs.idxRow, logicalY);
                gs.emitY++;
            }
        }
    }
    gs.frameRow++;
}

// Fills gs.err and frameRow; stops early on truncated or corrupt data.
void lzw_decode(GIFState &gs, int minCode)
{
    ImageBuffer<LzwTables> tbl = image_buffer<LzwTables>(1);
    if (!tbl) { gs.err = IMAGE_ERROR::NO_MEMORY; return; }
    const int clear = 1 << minCode, eoi = clear + 1;
    int codeSize = minCode + 1, next = eoi + 1, prev = -1;
    uint8_t first = 0;
    uint32_t bits = 0;
    int nbits = 0;
    for (int chan = 0; chan < clear; chan++) { tbl[0].prefix[chan] = 0; tbl[0].suffix[chan] = static_cast<uint8_t>(chan); }
    while (gs.err == IMAGE_ERROR::NONE && gs.frameRow < gs.frameH) {
        while (nbits < codeSize) {
            int byte = sub_block_byte(gs);
            if (byte < 0) return;  // sub-blocks ended before the last row
            bits |= static_cast<uint32_t>(byte) << nbits;
            nbits += 8;
        }
        int code = bits & ((1 << codeSize) - 1);
        bits >>= codeSize;
        nbits -= codeSize;
        if (code == clear) { codeSize = minCode + 1; next = eoi + 1; prev = -1; continue; }
        if (code == eoi) return;
        int sp = 0;
        int cur = code;
        if (prev < 0) {
            if (code >= clear) return;
            first = static_cast<uint8_t>(code);
            pixel_out(gs, first);
            prev = code;
            continue;
        }
        if (code >= next) {
            if (code > next) return;  // invalid
            tbl[0].stack[sp++] = first;  // KwKwK
            cur = prev;
        }
        while (cur >= clear) {
            if (sp >= 4095) return;
            tbl[0].stack[sp++] = tbl[0].suffix[cur];
            cur = tbl[0].prefix[cur];
        }
        first = static_cast<uint8_t>(cur);
        tbl[0].stack[sp++] = first;
        while (sp) pixel_out(gs, tbl[0].stack[--sp]);
        if (next < 4096) {  // table full: keep using the existing table until a clear (deferred clear)
            tbl[0].prefix[next] = static_cast<uint16_t>(prev);
            tbl[0].suffix[next] = first;
            next++;
            if (next == (1 << codeSize) && codeSize < 12) codeSize++;
        }
        prev = code;
    }
}

struct __attribute__((packed)) ScreenDescriptor {
    char signature[6];
    u16le_t width;
    u16le_t height;
    uint8_t flags;
    uint8_t background;
    uint8_t aspect;
};
static_assert(sizeof(ScreenDescriptor) == 13, "GIF screen descriptor is 13 bytes");

struct __attribute__((packed)) FrameDescriptor {
    u16le_t left;
    u16le_t top;
    u16le_t width;
    u16le_t height;
    uint8_t flags;
};
static_assert(sizeof(FrameDescriptor) == 9, "GIF image descriptor is 9 bytes");

// Reads blocks up to the first image descriptor, noting transparency from a graphic control block.
IMAGE_ERROR skip_to_image(GIFState &gs)
{
    ImageReader &reader = *gs.rd;
    for (;;) {
        int intro = reader.get();
        if (intro < 0) return IMAGE_ERROR::TRUNCATED;
        if (intro == 0x2C) return IMAGE_ERROR::NONE;
        if (intro != 0x21) return IMAGE_ERROR::CORRUPT;  // a trailer here means no image at all
        int label = reader.get();
        if (label < 0) return IMAGE_ERROR::TRUNCATED;
        bool first = true;
        for (;;) {  // sub-blocks
            int len = reader.get();
            if (len < 0) return IMAGE_ERROR::TRUNCATED;
            if (len == 0) break;
            if (label == 0xF9 && first && len >= 4) {
                uint8_t gce[4];
                if (reader.readn(gce, 4) != 4) return IMAGE_ERROR::TRUNCATED;
                if (gce[0] & 1) gs.transparent = gce[3];
                if (len > 4) reader.skip(len - 4);
            } else if (reader.skip(len) != static_cast<size_t>(len)) {
                return IMAGE_ERROR::TRUNCATED;
            }
            first = false;
        }
    }
}
}  // namespace

IMAGE_ERROR GIFDecoder::decode(ImageReader &reader, RowSink &sink)
{
    GIFState gs;
    memset(&gs, 0, sizeof(gs));
    gs.rd = &reader; gs.sink = &sink; gs.transparent = -1;

    ScreenDescriptor screen;
    if (reader.readn(reinterpret_cast<uint8_t *>(&screen), sizeof(screen)) != sizeof(screen)) return IMAGE_ERROR::TRUNCATED;
    gs.screenW = screen.width;
    gs.screenH = screen.height;
    if (!gs.screenW || !gs.screenH) return IMAGE_ERROR::CORRUPT;
    if (static_cast<size_t>(gs.screenW) * gs.screenH > kMaxSourcePixels) return IMAGE_ERROR::TOO_LARGE;
    if (screen.flags & 0x80) {
        int gctSize = 2 << (screen.flags & 7);
        if (reader.readn(gs.pal, gctSize * 3) != static_cast<size_t>(gctSize) * 3) return IMAGE_ERROR::TRUNCATED;
        gs.palCount = gctSize;
    }
    IMAGE_ERROR result = skip_to_image(gs);
    if (result != IMAGE_ERROR::NONE) return result;

    FrameDescriptor frame;
    if (reader.readn(reinterpret_cast<uint8_t *>(&frame), sizeof(frame)) != sizeof(frame)) return IMAGE_ERROR::TRUNCATED;
    gs.frameX = frame.left;
    gs.frameY = frame.top;
    gs.frameW = frame.width;
    gs.frameH = frame.height;
    gs.interlaced = frame.flags & 0x40;
    if (frame.flags & 0x80) {
        int lct = 2 << (frame.flags & 7);
        if (reader.readn(gs.pal, lct * 3) != static_cast<size_t>(lct) * 3) return IMAGE_ERROR::TRUNCATED;
        gs.palCount = lct;
    }
    int minCode = reader.get();
    if (minCode < 2 || minCode > 8) return IMAGE_ERROR::CORRUPT;
    if (gs.frameW <= 0 || gs.frameH <= 0) return IMAGE_ERROR::CORRUPT;
    if (gs.interlaced && static_cast<size_t>(gs.frameW) * gs.frameH > kMaxInterlaceBytes) return IMAGE_ERROR::TOO_LARGE;
    int dstW, dstH;
    result = sink.plan(gs.screenW, gs.screenH, &dstW, &dstH);
    if (result != IMAGE_ERROR::NONE) return result;

    ImageBuffer<uint8_t> idxRow = image_buffer<uint8_t>(gs.frameW);
    ImageBuffer<uint8_t> rgbRow = image_buffer<uint8_t>(static_cast<size_t>(gs.screenW) * 3);
    ImageBuffer<uint8_t> idxFull;
    if (gs.interlaced) idxFull = image_buffer<uint8_t>(static_cast<size_t>(gs.frameW) * gs.frameH);
    if (!idxRow || !rgbRow || (gs.interlaced && !idxFull)) return IMAGE_ERROR::NO_MEMORY;
    gs.idxRow = idxRow.get();
    gs.rgbRow = rgbRow.get();
    gs.idxFull = idxFull.get();
    result = sink.begin(gs.screenW, gs.screenH);
    if (result != IMAGE_ERROR::NONE) return result;
    lzw_decode(gs, minCode);
    if (gs.err != IMAGE_ERROR::NONE) return gs.err;
    if (gs.frameRow < gs.frameH) return IMAGE_ERROR::TRUNCATED;
    if (gs.interlaced) {
        // frame rows are all known now: emit the whole screen in order
        for (int logicalY = 0; logicalY < gs.screenH && gs.err == IMAGE_ERROR::NONE; logicalY++) {
            int frameRow = logicalY - gs.frameY;
            if (frameRow >= 0 && frameRow < gs.frameH) emit_frame_row(gs, gs.idxFull + static_cast<size_t>(frameRow) * gs.frameW, logicalY);
            else {
                memset(gs.rgbRow, 0, static_cast<size_t>(gs.screenW) * 3);
                gs.err = sink.row(logicalY, gs.rgbRow);
            }
        }
    } else {
        black_rows(gs, gs.screenH);
    }
    if (gs.err != IMAGE_ERROR::NONE) return gs.err;
    return sink.end();
}
