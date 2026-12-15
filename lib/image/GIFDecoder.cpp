// Streaming GIF decoder (first frame only). Rows are those of the LOGICAL screen;
// pixels outside the frame rect and transparent pixels are black.
#include "GIFDecoder.h"

#include "ImageLimits.h"
#include "ImageMemory.h"
#include "global_types.h"

#include <cstring>

namespace
{
struct LZWTables
{
    uint16_t prefix[4096];
    uint8_t suffix[4096];
    uint8_t stack[4096];
};

struct GIFState
{
    ImageReader *reader;
    RowSink *sink;
    int screenW, screenH;
    int frameX, frameY, frameW, frameH;
    bool interlaced;
    int transparent; // -1 none
    uint8_t pal[768];
    int palCount;
    uint8_t *idxRow;  // one frame row of indices
    uint8_t *rgbRow;  // one logical-screen row
    uint8_t *idxFull; // interlaced: frameW*frameH indices
    int emitY;        // next logical row to emit (non-interlaced)
    int rowFill;      // pixels in idxRow
    int frameRow;     // frame rows decoded so far
    IMAGE_ERROR err;
    uint8_t blkLen; // remaining bytes in the current sub-block
    bool blkEnd;    // terminator seen
};

int sub_block_byte(GIFState &state)
{
    while (state.blkLen == 0)
    {
        if (state.blkEnd)
            return -1;
        int len = state.reader->get();
        if (len < 0)
            return -2;
        if (len == 0)
        {
            state.blkEnd = true;
            return -1;
        }
        state.blkLen = static_cast<uint8_t>(len);
    }
    state.blkLen--;
    return state.reader->get();
}

void black_rows(GIFState &state, int upTo)
{
    memset(state.rgbRow, 0, static_cast<size_t>(state.screenW) * 3);
    while (state.err == IMAGE_ERROR::NONE && state.emitY < upTo)
        state.err = state.sink->row(state.emitY++, state.rgbRow);
}

void emit_frame_row(GIFState &state, const uint8_t *idx, int logicalY)
{
    // logicalY is the screen row for this frame row
    memset(state.rgbRow, 0, static_cast<size_t>(state.screenW) * 3);
    for (int pixel = 0; pixel < state.frameW; pixel++)
    {
        int screenX = state.frameX + pixel;
        if (screenX < 0 || screenX >= state.screenW)
            continue;
        int val = idx[pixel];
        if (val == state.transparent || val >= state.palCount)
            continue;
        memcpy(state.rgbRow + screenX * 3, state.pal + val * 3, 3);
    }
    state.err = state.sink->row(logicalY, state.rgbRow);
}

int interlace_row(int pos, int height)
{
    // map the pos-th stored row to its frame row
    int passRows[4] = {(height + 7) / 8, (height + 3) / 8, (height + 1) / 4, height / 2};
    static const int start[4] = {0, 4, 2, 1}, step[4] = {8, 8, 4, 2};
    for (int pass = 0; pass < 4; pass++)
    {
        if (pos < passRows[pass])
            return start[pass] + pos * step[pass];
        pos -= passRows[pass];
    }
    return height - 1;
}

void pixel_out(GIFState &state, uint8_t val)
{
    state.idxRow[state.rowFill++] = val;
    if (state.rowFill < state.frameW)
        return;
    state.rowFill = 0;
    if (state.frameRow >= state.frameH)
        return;
    if (state.interlaced)
    {
        int destRow = interlace_row(state.frameRow, state.frameH);
        memcpy(state.idxFull + static_cast<size_t>(destRow) * state.frameW, state.idxRow,
               state.frameW);
    }
    else
    {
        int logicalY = state.frameY + state.frameRow;
        if (logicalY >= 0 && logicalY < state.screenH)
        {
            black_rows(state, logicalY);
            if (state.err == IMAGE_ERROR::NONE && state.emitY == logicalY)
            {
                emit_frame_row(state, state.idxRow, logicalY);
                state.emitY++;
            }
        }
    }
    state.frameRow++;
}

// Fills state.err and frameRow; stops early on truncated or corrupt data.
void lzw_decode(GIFState &state, int minCode)
{
    ImageBuffer<LZWTables> tbl = image_buffer<LZWTables>(1);
    if (!tbl)
    {
        state.err = IMAGE_ERROR::NO_MEMORY;
        return;
    }
    const int clear = 1 << minCode, eoi = clear + 1;
    int codeSize = minCode + 1, next = eoi + 1, prev = -1;
    uint8_t first = 0;
    uint32_t bits = 0;
    int nbits = 0;
    for (int chan = 0; chan < clear; chan++)
    {
        tbl[0].prefix[chan] = 0;
        tbl[0].suffix[chan] = static_cast<uint8_t>(chan);
    }
    while (state.err == IMAGE_ERROR::NONE && state.frameRow < state.frameH)
    {
        while (nbits < codeSize)
        {
            int byte = sub_block_byte(state);
            if (byte < 0)
                return; // sub-blocks ended before the last row
            bits |= static_cast<uint32_t>(byte) << nbits;
            nbits += 8;
        }
        int code = bits & ((1 << codeSize) - 1);
        bits >>= codeSize;
        nbits -= codeSize;
        if (code == clear)
        {
            codeSize = minCode + 1;
            next = eoi + 1;
            prev = -1;
            continue;
        }
        if (code == eoi)
            return;
        int stackLen = 0;
        int cur = code;
        if (prev < 0)
        {
            if (code >= clear)
                return;
            first = static_cast<uint8_t>(code);
            pixel_out(state, first);
            prev = code;
            continue;
        }
        if (code >= next)
        {
            if (code > next)
                return;                       // invalid
            tbl[0].stack[stackLen++] = first; // KwKwK
            cur = prev;
        }
        while (cur >= clear)
        {
            if (stackLen >= 4095)
                return;
            tbl[0].stack[stackLen++] = tbl[0].suffix[cur];
            cur = tbl[0].prefix[cur];
        }
        first = static_cast<uint8_t>(cur);
        tbl[0].stack[stackLen++] = first;
        while (stackLen)
            pixel_out(state, tbl[0].stack[--stackLen]);
        if (next < 4096)
        { // table full: keep using the existing table until a clear (deferred clear)
            tbl[0].prefix[next] = static_cast<uint16_t>(prev);
            tbl[0].suffix[next] = first;
            next++;
            if (next == (1 << codeSize) && codeSize < 12)
                codeSize++;
        }
        prev = code;
    }
}

struct __attribute__((packed)) ScreenDescriptor
{
    char signature[6];
    u16le_t width;
    u16le_t height;
    uint8_t flags;
    uint8_t background;
    uint8_t aspect;
};
static_assert(sizeof(ScreenDescriptor) == 13, "GIF screen descriptor is 13 bytes");

struct __attribute__((packed)) FrameDescriptor
{
    u16le_t left;
    u16le_t top;
    u16le_t width;
    u16le_t height;
    uint8_t flags;
};
static_assert(sizeof(FrameDescriptor) == 9, "GIF image descriptor is 9 bytes");

// Reads blocks up to the first image descriptor, noting transparency from a graphic
// control block.
IMAGE_ERROR skip_to_image(GIFState &state)
{
    ImageReader &reader = *state.reader;
    for (;;)
    {
        int intro = reader.get();
        if (intro < 0)
            return IMAGE_ERROR::TRUNCATED;
        if (intro == 0x2C)
            return IMAGE_ERROR::NONE;
        if (intro != 0x21)
            return IMAGE_ERROR::CORRUPT; // a trailer here means no image at all
        int label = reader.get();
        if (label < 0)
            return IMAGE_ERROR::TRUNCATED;
        bool first = true;
        for (;;)
        { // sub-blocks
            int len = reader.get();
            if (len < 0)
                return IMAGE_ERROR::TRUNCATED;
            if (len == 0)
                break;
            if (label == 0xF9 && first && len >= 4)
            {
                uint8_t gce[4];
                if (reader.readn(gce, 4) != 4)
                    return IMAGE_ERROR::TRUNCATED;
                if (gce[0] & 1)
                    state.transparent = gce[3];
                if (len > 4)
                    reader.skip(len - 4);
            }
            else if (reader.skip(len) != static_cast<size_t>(len))
            {
                return IMAGE_ERROR::TRUNCATED;
            }
            first = false;
        }
    }
}
} // namespace

IMAGE_ERROR GIFDecoder::decode(ImageReader &reader, RowSink &sink)
{
    GIFState state;
    memset(&state, 0, sizeof(state));
    state.reader = &reader;
    state.sink = &sink;
    state.transparent = -1;

    ScreenDescriptor screen;
    if (reader.readn(reinterpret_cast<uint8_t *>(&screen), sizeof(screen)) != sizeof(screen))
        return IMAGE_ERROR::TRUNCATED;
    state.screenW = screen.width;
    state.screenH = screen.height;
    if (!state.screenW || !state.screenH)
        return IMAGE_ERROR::CORRUPT;
    if (static_cast<size_t>(state.screenW) * state.screenH > kMaxSourcePixels)
        return IMAGE_ERROR::TOO_LARGE;
    if (screen.flags & 0x80)
    {
        int gctSize = 2 << (screen.flags & 7);
        if (reader.readn(state.pal, gctSize * 3) != static_cast<size_t>(gctSize) * 3)
            return IMAGE_ERROR::TRUNCATED;
        state.palCount = gctSize;
    }
    IMAGE_ERROR result = skip_to_image(state);
    if (result != IMAGE_ERROR::NONE)
        return result;

    FrameDescriptor frame;
    if (reader.readn(reinterpret_cast<uint8_t *>(&frame), sizeof(frame)) != sizeof(frame))
        return IMAGE_ERROR::TRUNCATED;
    state.frameX = frame.left;
    state.frameY = frame.top;
    state.frameW = frame.width;
    state.frameH = frame.height;
    state.interlaced = frame.flags & 0x40;
    if (frame.flags & 0x80)
    {
        int lct = 2 << (frame.flags & 7);
        if (reader.readn(state.pal, lct * 3) != static_cast<size_t>(lct) * 3)
            return IMAGE_ERROR::TRUNCATED;
        state.palCount = lct;
    }
    int minCode = reader.get();
    if (minCode < 2 || minCode > 8)
        return IMAGE_ERROR::CORRUPT;
    if (state.frameW <= 0 || state.frameH <= 0)
        return IMAGE_ERROR::CORRUPT;
    if (state.interlaced &&
        static_cast<size_t>(state.frameW) * state.frameH > kMaxInterlaceBytes)
        return IMAGE_ERROR::TOO_LARGE;
    int dstW, dstH;
    result = sink.plan(state.screenW, state.screenH, &dstW, &dstH);
    if (result != IMAGE_ERROR::NONE)
        return result;

    ImageBuffer<uint8_t> idxRow = image_buffer<uint8_t>(state.frameW);
    ImageBuffer<uint8_t> rgbRow =
        image_buffer<uint8_t>(static_cast<size_t>(state.screenW) * 3);
    ImageBuffer<uint8_t> idxFull;
    if (state.interlaced)
        idxFull = image_buffer<uint8_t>(static_cast<size_t>(state.frameW) * state.frameH);
    if (!idxRow || !rgbRow || (state.interlaced && !idxFull))
        return IMAGE_ERROR::NO_MEMORY;
    state.idxRow = idxRow.get();
    state.rgbRow = rgbRow.get();
    state.idxFull = idxFull.get();
    result = sink.begin(state.screenW, state.screenH);
    if (result != IMAGE_ERROR::NONE)
        return result;
    lzw_decode(state, minCode);
    if (state.err != IMAGE_ERROR::NONE)
        return state.err;
    if (state.frameRow < state.frameH)
        return IMAGE_ERROR::TRUNCATED;
    if (state.interlaced)
    {
        // frame rows are all known now: emit the whole screen in order
        for (int logicalY = 0; logicalY < state.screenH && state.err == IMAGE_ERROR::NONE;
             logicalY++)
        {
            int frameRow = logicalY - state.frameY;
            if (frameRow >= 0 && frameRow < state.frameH)
                emit_frame_row(state,
                               state.idxFull + static_cast<size_t>(frameRow) * state.frameW,
                               logicalY);
            else
            {
                memset(state.rgbRow, 0, static_cast<size_t>(state.screenW) * 3);
                state.err = sink.row(logicalY, state.rgbRow);
            }
        }
    }
    else
    {
        black_rows(state, state.screenH);
    }
    if (state.err != IMAGE_ERROR::NONE)
        return state.err;
    return sink.end();
}
