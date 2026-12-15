// Streaming PNG decoder: tinfl (miniz ROM API) + scanline unfilter, no seeking.
#include "PNGDecoder.h"

#include "ImageLimits.h"
#include "ImageMemory.h"
#include "global_types.h"
#include "image_rom.h"

#include <cstring>

namespace
{
constexpr size_t kDictSize = TINFL_LZ_DICT_SIZE; // 32768, power of two
// sizeof(tinfl_decompressor) with the ESP32 ROM miniz.h (xtensa-gcc); the host miniz 3.x
// struct is smaller.
constexpr size_t kTinflRomBytes = 10992;

struct PNGState
{
    // header
    uint32_t width, height;
    uint8_t depth, ctype, interlace;
    int channels, bitsPerPixel, bytesPerPixel;
    // palette / transparency
    uint8_t pal[768];
    uint8_t palAlpha[256];
    int palCount;
    bool hasTrnsKey;
    uint16_t trnsKey[3];
    // buffers
    uint8_t *prev, *cur, *rgb; // scanlines (filter byte + stride) and one RGB row
    uint8_t *full;             // deinterlaced RGB (Adam7 only)
    size_t strideMax;
    // pass state
    int pass; // 0 for non-interlaced, 1..7 Adam7
    uint32_t passW, passH, passY, passStride;
    size_t curFill;
    RowSink *sink;
    IMAGE_ERROR err;
    uint32_t rowsDone; // image rows emitted (non-interlaced) / passes finished
    bool finished;
};

const uint8_t kAdamX0[7] = {0, 4, 0, 2, 0, 1, 0}, kAdamY0[7] = {0, 0, 4, 0, 2, 0, 1};
const uint8_t kAdamDX[7] = {8, 8, 4, 4, 2, 2, 1}, kAdamDY[7] = {8, 8, 8, 4, 4, 2, 2};

inline uint8_t comp(uint8_t chan, uint8_t alpha)
{ return static_cast<uint8_t>((chan * alpha + 127) / 255); }

inline int paeth(int left, int above, int upLeft)
{
    int estimate = left + above - upLeft;
    int distLeft = estimate > left ? estimate - left : left - estimate;
    int distUp = estimate > above ? estimate - above : above - estimate;
    int distUpLeft = estimate > upLeft ? estimate - upLeft : upLeft - estimate;
    if (distLeft <= distUp && distLeft <= distUpLeft)
        return left;
    return distUp <= distUpLeft ? above : upLeft;
}

IMAGE_ERROR unfilter(PNGState &state, uint8_t *row /*after filter byte*/, const uint8_t *above,
                     size_t stride, int filter)
{
    int bpp = state.bytesPerPixel;
    switch (filter)
    {
    case 0:
        break;
    case 1:
        for (size_t idx = bpp; idx < stride; idx++)
            row[idx] = static_cast<uint8_t>(row[idx] + row[idx - bpp]);
        break;
    case 2:
        for (size_t idx = 0; idx < stride; idx++)
            row[idx] = static_cast<uint8_t>(row[idx] + above[idx]);
        break;
    case 3:
        for (size_t idx = 0; idx < stride; idx++)
        {
            int left = idx >= static_cast<size_t>(bpp) ? row[idx - bpp] : 0;
            row[idx] = static_cast<uint8_t>(row[idx] + ((left + above[idx]) >> 1));
        }
        break;
    case 4:
        for (size_t idx = 0; idx < stride; idx++)
        {
            int left = idx >= static_cast<size_t>(bpp) ? row[idx - bpp] : 0;
            int upLeft = idx >= static_cast<size_t>(bpp) ? above[idx - bpp] : 0;
            row[idx] = static_cast<uint8_t>(row[idx] + paeth(left, above[idx], upLeft));
        }
        break;
    default:
        return IMAGE_ERROR::CORRUPT;
    }
    return IMAGE_ERROR::NONE;
}

// Convert n pixels of a raw (unfiltered) scanline to RGB888, alpha over black.
void to_rgb(const PNGState &state, const uint8_t *raw, uint32_t count, uint8_t *out)
{
    const int depth = state.depth;
    for (uint32_t pixel = 0; pixel < count; pixel++)
    {
        uint8_t red, green, blue;
        switch (state.ctype)
        {
        case 0: { // gray
            uint32_t val;
            uint8_t gray;
            if (depth == 16)
            {
                const u16be_t *samples = reinterpret_cast<const u16be_t *>(raw);
                val = samples[pixel];
                gray = raw[pixel * 2];
            }
            else if (depth == 8)
            {
                val = gray = raw[pixel];
            }
            else
            {
                int perByte = 8 / depth;
                int shift = 8 - depth * (pixel % perByte + 1);
                val = (raw[pixel / perByte] >> shift) & ((1 << depth) - 1);
                gray = static_cast<uint8_t>(val * 255 / ((1 << depth) - 1));
            }
            if (state.hasTrnsKey && val == state.trnsKey[0])
                gray = 0;
            red = green = blue = gray;
            break;
        }
        case 2: { // RGB
            uint16_t rgbVal[3];
            if (depth == 16)
            {
                const u16be_t *samples = reinterpret_cast<const u16be_t *>(raw);
                for (int chan = 0; chan < 3; chan++)
                    rgbVal[chan] = samples[pixel * 3 + chan];
                red = raw[pixel * 6];
                green = raw[pixel * 6 + 2];
                blue = raw[pixel * 6 + 4];
            }
            else
            {
                red = raw[pixel * 3];
                green = raw[pixel * 3 + 1];
                blue = raw[pixel * 3 + 2];
                rgbVal[0] = red;
                rgbVal[1] = green;
                rgbVal[2] = blue;
            }
            if (state.hasTrnsKey && rgbVal[0] == state.trnsKey[0] &&
                rgbVal[1] == state.trnsKey[1] && rgbVal[2] == state.trnsKey[2])
                red = green = blue = 0;
            break;
        }
        case 3: { // palette
            int perByte = 8 / depth;
            uint32_t idx;
            if (depth == 8)
                idx = raw[pixel];
            else
                idx = (raw[pixel / perByte] >> (8 - depth * (pixel % perByte + 1))) &
                      ((1 << depth) - 1);
            if (static_cast<int>(idx) >= state.palCount)
            {
                red = green = blue = 0;
                break;
            }
            uint8_t alpha = state.palAlpha[idx];
            red = comp(state.pal[idx * 3], alpha);
            green = comp(state.pal[idx * 3 + 1], alpha);
            blue = comp(state.pal[idx * 3 + 2], alpha);
            break;
        }
        case 4: { // gray + alpha
            uint8_t gray = depth == 16 ? raw[pixel * 4] : raw[pixel * 2];
            uint8_t alpha = depth == 16 ? raw[pixel * 4 + 2] : raw[pixel * 2 + 1];
            red = green = blue = comp(gray, alpha);
            break;
        }
        default: { // 6: RGBA
            int step = depth == 16 ? 8 : 4, off = depth == 16 ? 2 : 1;
            const uint8_t *src = raw + pixel * step;
            uint8_t alpha = src[3 * off];
            red = comp(src[0], alpha);
            green = comp(src[off], alpha);
            blue = comp(src[2 * off], alpha);
            break;
        }
        }
        out[pixel * 3] = red;
        out[pixel * 3 + 1] = green;
        out[pixel * 3 + 2] = blue;
    }
}

// start the next Adam7 pass that has pixels; returns false when all done
bool next_pass(PNGState &state)
{
    while (state.pass < 7)
    {
        int pidx = state.pass++;
        uint32_t passWidth = (state.width + kAdamDX[pidx] - 1 - kAdamX0[pidx]) / kAdamDX[pidx];
        uint32_t passHeight =
            (state.height + kAdamDY[pidx] - 1 - kAdamY0[pidx]) / kAdamDY[pidx];
        if (state.width <= kAdamX0[pidx] || state.height <= kAdamY0[pidx] || !passWidth ||
            !passHeight)
            continue;
        state.passW = passWidth;
        state.passH = passHeight;
        state.passY = 0;
        state.passStride = (passWidth * state.bitsPerPixel + 7) / 8;
        memset(state.prev, 0, state.strideMax + 1);
        return true;
    }
    return false;
}

// a complete scanline (filter byte + data) is in state.cur
void scanline_done(PNGState &state)
{
    uint8_t *data = state.cur + 1;
    state.err = unfilter(state, data, state.prev + 1, state.passStride, state.cur[0]);
    if (state.err != IMAGE_ERROR::NONE)
        return;
    to_rgb(state, data, state.passW, state.rgb);
    if (state.interlace)
    {
        int pidx = state.pass - 1;
        uint32_t destY = kAdamY0[pidx] + state.passY * kAdamDY[pidx];
        uint8_t *line = state.full + static_cast<size_t>(destY) * state.width * 3;
        for (uint32_t pixel = 0; pixel < state.passW; pixel++)
        {
            uint32_t destX = kAdamX0[pidx] + pixel * kAdamDX[pidx];
            memcpy(line + destX * 3, state.rgb + pixel * 3, 3);
        }
    }
    else
    {
        state.err = state.sink->row(static_cast<int>(state.passY), state.rgb);
    }
    uint8_t *tmp = state.prev;
    state.prev = state.cur;
    state.cur = tmp;
    state.passY++;
    if (state.passY >= state.passH)
    {
        if (!state.interlace || !next_pass(state))
            state.finished = true;
    }
}

void feed(PNGState &state, const uint8_t *data, size_t count)
{
    while (count && !state.finished && state.err == IMAGE_ERROR::NONE)
    {
        size_t need = state.passStride + 1 - state.curFill;
        size_t take = count < need ? count : need;
        memcpy(state.cur + state.curFill, data, take);
        state.curFill += take;
        data += take;
        count -= take;
        if (state.curFill == state.passStride + 1)
        {
            state.curFill = 0;
            scanline_done(state);
        }
    }
}

struct __attribute__((packed)) ChunkHeader
{
    u32be_t length;
    char type[4];
};

struct __attribute__((packed)) HeaderChunk
{
    u32be_t width;
    u32be_t height;
    uint8_t depth;
    uint8_t colorType;
    uint8_t compression;
    uint8_t filterMethod;
    uint8_t interlace;
};
static_assert(sizeof(HeaderChunk) == 13, "IHDR is 13 bytes");

struct __attribute__((packed)) KeyTrns
{
    u16be_t value[3];
};

bool chunk_is(const ChunkHeader &chunk, const char *type)
{ return memcmp(chunk.type, type, 4) == 0; }

// Reads chunks up to the first IDAT; returns its length in *idatLength.
IMAGE_ERROR read_leading_chunks(ImageReader &reader, PNGState &state, size_t *idatLength)
{
    bool haveHeader = false;
    for (;;)
    { // chunks before first IDAT
        ChunkHeader chunk;
        if (reader.readn(reinterpret_cast<uint8_t *>(&chunk), sizeof(chunk)) != sizeof(chunk))
            return IMAGE_ERROR::TRUNCATED;
        uint32_t len = chunk.length;
        if (chunk_is(chunk, "IHDR"))
        {
            HeaderChunk hdr;
            if (len != sizeof(hdr) ||
                reader.readn(reinterpret_cast<uint8_t *>(&hdr), sizeof(hdr)) != sizeof(hdr))
                return IMAGE_ERROR::CORRUPT;
            state.width = hdr.width;
            state.height = hdr.height;
            state.depth = hdr.depth;
            state.ctype = hdr.colorType;
            state.interlace = hdr.interlace;
            haveHeader = true;
            bool depthOk = false;
            switch (state.ctype)
            {
            case 0:
                state.channels = 1;
                depthOk = state.depth == 1 || state.depth == 2 || state.depth == 4 ||
                          state.depth == 8 || state.depth == 16;
                break;
            case 2:
                state.channels = 3;
                depthOk = state.depth == 8 || state.depth == 16;
                break;
            case 3:
                state.channels = 1;
                depthOk = state.depth == 1 || state.depth == 2 || state.depth == 4 ||
                          state.depth == 8;
                break;
            case 4:
                state.channels = 2;
                depthOk = state.depth == 8 || state.depth == 16;
                break;
            case 6:
                state.channels = 4;
                depthOk = state.depth == 8 || state.depth == 16;
                break;
            }
            if (!depthOk || hdr.compression != 0 || hdr.filterMethod != 0 ||
                state.interlace > 1 || !state.width || !state.height || state.width > 65535 ||
                state.height > 65535)
                return IMAGE_ERROR::CORRUPT;
            if (static_cast<size_t>(state.width) * state.height > kMaxSourcePixels)
                return IMAGE_ERROR::TOO_LARGE;
            state.bitsPerPixel = state.channels * state.depth;
            state.bytesPerPixel = state.bitsPerPixel >= 8 ? state.bitsPerPixel / 8 : 1;
            reader.skip(4);
        }
        else if (chunk_is(chunk, "PLTE"))
        {
            if (len > 768 || len % 3)
                return IMAGE_ERROR::CORRUPT;
            if (reader.readn(state.pal, len) != len)
                return IMAGE_ERROR::TRUNCATED;
            state.palCount = len / 3;
            reader.skip(4);
        }
        else if (chunk_is(chunk, "tRNS"))
        {
            uint8_t tbuf[256];
            uint32_t keep = len > 256 ? 256 : len;
            if (reader.readn(tbuf, keep) != keep)
                return IMAGE_ERROR::TRUNCATED;
            if (len > keep)
                reader.skip(len - keep);
            if (state.ctype == 3)
            {
                memcpy(state.palAlpha, tbuf, keep);
            }
            else if (state.ctype == 0 && keep >= 2)
            {
                state.hasTrnsKey = true;
                KeyTrns key = {};
                memcpy(&key, tbuf, sizeof(uint16_t));
                state.trnsKey[0] = key.value[0];
            }
            else if (state.ctype == 2 && keep >= 6)
            {
                state.hasTrnsKey = true;
                KeyTrns key = {};
                memcpy(&key, tbuf, sizeof(key));
                for (int chan = 0; chan < 3; chan++)
                    state.trnsKey[chan] = key.value[chan];
            }
            reader.skip(4);
        }
        else if (chunk_is(chunk, "IDAT"))
        {
            if (!haveHeader)
                return IMAGE_ERROR::CORRUPT;
            *idatLength = len;
            return IMAGE_ERROR::NONE;
        }
        else if (chunk_is(chunk, "IEND"))
        {
            return IMAGE_ERROR::CORRUPT;
        }
        else
        { // unknown/ancillary: read and discard
            if (reader.skip(static_cast<size_t>(len) + 4) != static_cast<size_t>(len) + 4)
                return IMAGE_ERROR::TRUNCATED;
        }
    }
}
} // namespace

IMAGE_ERROR PNGDecoder::decode(ImageReader &reader, RowSink &sink)
{
    PNGState state;
    memset(&state, 0, sizeof(state));
    state.sink = &sink;
    memset(state.palAlpha, 255, sizeof(state.palAlpha));

    uint8_t sig[8];
    if (reader.readn(sig, sizeof(sig)) != sizeof(sig))
        return IMAGE_ERROR::TRUNCATED;
    size_t chunkRem = 0;
    IMAGE_ERROR result = read_leading_chunks(reader, state, &chunkRem);
    if (result != IMAGE_ERROR::NONE)
        return result;

    int destW, destH;
    result = sink.plan(state.width, state.height, &destW, &destH);
    if (result != IMAGE_ERROR::NONE)
        return result;
    if (state.interlace &&
        static_cast<size_t>(state.width) * state.height * 3 > kMaxInterlaceBytes)
        return IMAGE_ERROR::TOO_LARGE;

    state.strideMax = (static_cast<size_t>(state.width) * state.bitsPerPixel + 7) / 8;
    ImageBuffer<uint8_t> prevLine = image_buffer<uint8_t>(state.strideMax + 1);
    ImageBuffer<uint8_t> curLine = image_buffer<uint8_t>(state.strideMax + 1);
    ImageBuffer<uint8_t> rgbRow = image_buffer<uint8_t>(static_cast<size_t>(state.width) * 3);
    ImageBuffer<uint8_t> dict = image_buffer<uint8_t>(kDictSize);
    // sized as on the device: the host miniz struct is smaller than the ROM one
    ImageBuffer<uint8_t> inflateState = image_buffer<uint8_t>(
        sizeof(tinfl_decompressor) > kTinflRomBytes ? sizeof(tinfl_decompressor)
                                                    : kTinflRomBytes);
    if (!prevLine || !curLine || !rgbRow || !dict || !inflateState)
        return IMAGE_ERROR::NO_MEMORY;
    state.prev = prevLine.get();
    state.cur = curLine.get();
    state.rgb = rgbRow.get();
    tinfl_decompressor *inf = reinterpret_cast<tinfl_decompressor *>(inflateState.get());
    ImageBuffer<uint8_t> fullFrame;
    if (state.interlace)
    {
        fullFrame = image_buffer<uint8_t>(static_cast<size_t>(state.width) * state.height * 3);
        if (!fullFrame)
            return IMAGE_ERROR::NO_MEMORY;
        state.full = fullFrame.get();
        next_pass(state);
    }
    else
    {
        state.passW = state.width;
        state.passH = state.height;
        state.passY = 0;
        state.passStride = state.strideMax;
    }
    result = sink.begin(state.width, state.height);
    if (result != IMAGE_ERROR::NONE)
        return result;

    tinfl_init(inf);
    size_t dictOfs = 0;
    while (!state.finished)
    {
        if (chunkRem == 0)
        { // next IDAT?
            ChunkHeader chunk;
            reader.skip(4); // CRC (ignored)
            if (reader.readn(reinterpret_cast<uint8_t *>(&chunk), sizeof(chunk)) !=
                    sizeof(chunk) ||
                !chunk_is(chunk, "IDAT"))
                return IMAGE_ERROR::TRUNCATED;
            chunkRem = chunk.length;
            continue;
        }
        size_t avail;
        const uint8_t *input = reader.window(&avail);
        if (!avail)
            return IMAGE_ERROR::TRUNCATED;
        if (avail > chunkRem)
            avail = chunkRem;
        size_t inSize = avail, outSize = kDictSize - dictOfs;
        tinfl_status status =
            tinfl_decompress(inf, input, &inSize, dict.get(), dict.get() + dictOfs, &outSize,
                             TINFL_FLAG_PARSE_ZLIB_HEADER | TINFL_FLAG_HAS_MORE_INPUT);
        reader.consume(inSize);
        chunkRem -= inSize;
        feed(state, dict.get() + dictOfs, outSize);
        dictOfs = (dictOfs + outSize) & (kDictSize - 1);
        if (state.err != IMAGE_ERROR::NONE)
            return state.err;
        if (status < 0)
            return IMAGE_ERROR::CORRUPT;
        if (status == TINFL_STATUS_DONE && !state.finished)
            return IMAGE_ERROR::TRUNCATED;
    }
    if (state.interlace)
    {
        for (uint32_t row = 0; row < state.height; row++)
        {
            result = sink.row(row, state.full + static_cast<size_t>(row) * state.width * 3);
            if (result != IMAGE_ERROR::NONE)
                return result;
        }
    }
    return sink.end();
}
