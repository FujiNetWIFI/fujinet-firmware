// Streaming PNG decoder: tinfl (miniz ROM API) + scanline unfilter, no seeking.
#include "PNGDecoder.h"

#include "ImageLimits.h"
#include "ImageMemory.h"
#include "global_types.h"
#include "image_rom.h"

#include <cstring>

namespace {
constexpr size_t kDictSize = TINFL_LZ_DICT_SIZE;  // 32768, power of two
// sizeof(tinfl_decompressor) with the ESP32 ROM miniz.h (xtensa-gcc); the host miniz 3.x struct is smaller
constexpr size_t kTinflRomBytes = 10992;

struct PNGState {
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
    uint8_t *prev, *cur, *rgb;  // scanlines (filter byte + stride) and one RGB row
    uint8_t *full;              // deinterlaced RGB (Adam7 only)
    size_t strideMax;
    // pass state
    int pass;                   // 0 for non-interlaced, 1..7 Adam7
    uint32_t passW, passH, passY, passStride;
    size_t curFill;
    RowSink *sink;
    IMAGE_ERROR err;
    uint32_t rowsDone;          // image rows emitted (non-interlaced) / passes finished
    bool finished;
};

const uint8_t kAdamX0[7] = {0, 4, 0, 2, 0, 1, 0}, kAdamY0[7] = {0, 0, 4, 0, 2, 0, 1};
const uint8_t kAdamDX[7] = {8, 8, 4, 4, 2, 2, 1}, kAdamDY[7] = {8, 8, 8, 4, 4, 2, 2};

inline uint8_t comp(uint8_t chan, uint8_t alpha) { return static_cast<uint8_t>((chan * alpha + 127) / 255); }

inline int paeth(int left, int up, int upLeft)
{
    int pp = left + up - upLeft;
    int pa = pp > left ? pp - left : left - pp;
    int pb = pp > up ? pp - up : up - pp;
    int pc = pp > upLeft ? pp - upLeft : upLeft - pp;
    if (pa <= pb && pa <= pc) return left;
    return pb <= pc ? up : upLeft;
}

IMAGE_ERROR unfilter(PNGState &st, uint8_t *row /*after filter byte*/, const uint8_t *above, size_t stride, int filter)
{
    int bpp = st.bytesPerPixel;
    switch (filter) {
    case 0: break;
    case 1:
        for (size_t idx = bpp; idx < stride; idx++) row[idx] = static_cast<uint8_t>(row[idx] + row[idx - bpp]);
        break;
    case 2:
        for (size_t idx = 0; idx < stride; idx++) row[idx] = static_cast<uint8_t>(row[idx] + above[idx]);
        break;
    case 3:
        for (size_t idx = 0; idx < stride; idx++) {
            int left = idx >= static_cast<size_t>(bpp) ? row[idx - bpp] : 0;
            row[idx] = static_cast<uint8_t>(row[idx] + ((left + above[idx]) >> 1));
        }
        break;
    case 4:
        for (size_t idx = 0; idx < stride; idx++) {
            int left = idx >= static_cast<size_t>(bpp) ? row[idx - bpp] : 0;
            int upLeft = idx >= static_cast<size_t>(bpp) ? above[idx - bpp] : 0;
            row[idx] = static_cast<uint8_t>(row[idx] + paeth(left, above[idx], upLeft));
        }
        break;
    default: return IMAGE_ERROR::CORRUPT;
    }
    return IMAGE_ERROR::NONE;
}

// Convert n pixels of a raw (unfiltered) scanline to RGB888, alpha over black.
void to_rgb(const PNGState &st, const uint8_t *raw, uint32_t count, uint8_t *out)
{
    const int depth = st.depth;
    for (uint32_t px = 0; px < count; px++) {
        uint8_t red, green, blue;
        switch (st.ctype) {
        case 0: {  // gray
            uint32_t val;
            uint8_t gray;
            if (depth == 16) {
                val = (raw[px * 2] << 8) | raw[px * 2 + 1];
                gray = raw[px * 2];
            } else if (depth == 8) {
                val = gray = raw[px];
            } else {
                int perByte = 8 / depth;
                int shift = 8 - depth * (px % perByte + 1);
                val = (raw[px / perByte] >> shift) & ((1 << depth) - 1);
                gray = static_cast<uint8_t>(val * 255 / ((1 << depth) - 1));
            }
            if (st.hasTrnsKey && val == st.trnsKey[0]) gray = 0;
            red = green = blue = gray;
            break;
        }
        case 2: {  // RGB
            uint16_t rgbVal[3];
            if (depth == 16) {
                for (int chan = 0; chan < 3; chan++) rgbVal[chan] = (raw[px * 6 + chan * 2] << 8) | raw[px * 6 + chan * 2 + 1];
                red = raw[px * 6]; green = raw[px * 6 + 2]; blue = raw[px * 6 + 4];
            } else {
                red = raw[px * 3]; green = raw[px * 3 + 1]; blue = raw[px * 3 + 2];
                rgbVal[0] = red; rgbVal[1] = green; rgbVal[2] = blue;
            }
            if (st.hasTrnsKey && rgbVal[0] == st.trnsKey[0] && rgbVal[1] == st.trnsKey[1] && rgbVal[2] == st.trnsKey[2])
                red = green = blue = 0;
            break;
        }
        case 3: {  // palette
            int perByte = 8 / depth;
            uint32_t idx;
            if (depth == 8) idx = raw[px];
            else idx = (raw[px / perByte] >> (8 - depth * (px % perByte + 1))) & ((1 << depth) - 1);
            if (static_cast<int>(idx) >= st.palCount) { red = green = blue = 0; break; }
            uint8_t alpha = st.palAlpha[idx];
            red = comp(st.pal[idx * 3], alpha); green = comp(st.pal[idx * 3 + 1], alpha); blue = comp(st.pal[idx * 3 + 2], alpha);
            break;
        }
        case 4: {  // gray + alpha
            uint8_t gray = depth == 16 ? raw[px * 4] : raw[px * 2];
            uint8_t alpha = depth == 16 ? raw[px * 4 + 2] : raw[px * 2 + 1];
            red = green = blue = comp(gray, alpha);
            break;
        }
        default: {  // 6: RGBA
            int step = depth == 16 ? 8 : 4, off = depth == 16 ? 2 : 1;
            const uint8_t *src = raw + px * step;
            uint8_t alpha = src[3 * off];
            red = comp(src[0], alpha); green = comp(src[off], alpha); blue = comp(src[2 * off], alpha);
            break;
        }
        }
        out[px * 3] = red; out[px * 3 + 1] = green; out[px * 3 + 2] = blue;
    }
}

// start the next Adam7 pass that has pixels; returns false when all done
bool next_pass(PNGState &st)
{
    while (st.pass < 7) {
        int pidx = st.pass++;
        uint32_t pw = (st.width + kAdamDX[pidx] - 1 - kAdamX0[pidx]) / kAdamDX[pidx];
        uint32_t ph = (st.height + kAdamDY[pidx] - 1 - kAdamY0[pidx]) / kAdamDY[pidx];
        if (st.width <= kAdamX0[pidx] || st.height <= kAdamY0[pidx] || !pw || !ph) continue;
        st.passW = pw; st.passH = ph; st.passY = 0;
        st.passStride = (pw * st.bitsPerPixel + 7) / 8;
        memset(st.prev, 0, st.strideMax + 1);
        return true;
    }
    return false;
}

// a complete scanline (filter byte + data) is in st.cur
void scanline_done(PNGState &st)
{
    uint8_t *data = st.cur + 1;
    st.err = unfilter(st, data, st.prev + 1, st.passStride, st.cur[0]);
    if (st.err != IMAGE_ERROR::NONE) return;
    to_rgb(st, data, st.passW, st.rgb);
    if (st.interlace) {
        int pidx = st.pass - 1;
        uint32_t destY = kAdamY0[pidx] + st.passY * kAdamDY[pidx];
        uint8_t *line = st.full + static_cast<size_t>(destY) * st.width * 3;
        for (uint32_t px = 0; px < st.passW; px++) {
            uint32_t destX = kAdamX0[pidx] + px * kAdamDX[pidx];
            memcpy(line + destX * 3, st.rgb + px * 3, 3);
        }
    } else {
        st.err = st.sink->row(static_cast<int>(st.passY), st.rgb);
    }
    uint8_t *tmp = st.prev; st.prev = st.cur; st.cur = tmp;
    st.passY++;
    if (st.passY >= st.passH) {
        if (!st.interlace || !next_pass(st)) st.finished = true;
    }
}

void feed(PNGState &st, const uint8_t *data, size_t count)
{
    while (count && !st.finished && st.err == IMAGE_ERROR::NONE) {
        size_t need = st.passStride + 1 - st.curFill;
        size_t take = count < need ? count : need;
        memcpy(st.cur + st.curFill, data, take);
        st.curFill += take; data += take; count -= take;
        if (st.curFill == st.passStride + 1) {
            st.curFill = 0;
            scanline_done(st);
        }
    }
}

struct __attribute__((packed)) ChunkHeader {
    u32be_t length;
    char type[4];
};

struct __attribute__((packed)) HeaderChunk {
    u32be_t width;
    u32be_t height;
    uint8_t depth;
    uint8_t colorType;
    uint8_t compression;
    uint8_t filterMethod;
    uint8_t interlace;
};
static_assert(sizeof(HeaderChunk) == 13, "IHDR is 13 bytes");

struct __attribute__((packed)) KeyTrns {
    u16be_t value[3];
};

bool chunk_is(const ChunkHeader &chunk, const char *type) { return memcmp(chunk.type, type, 4) == 0; }

// Reads chunks up to the first IDAT; returns its length in *idatLength.
IMAGE_ERROR read_leading_chunks(ImageReader &reader, PNGState &st, size_t *idatLength)
{
    bool haveHeader = false;
    for (;;) {  // chunks before first IDAT
        ChunkHeader chunk;
        if (reader.readn(reinterpret_cast<uint8_t *>(&chunk), sizeof(chunk)) != sizeof(chunk)) return IMAGE_ERROR::TRUNCATED;
        uint32_t len = chunk.length;
        if (chunk_is(chunk, "IHDR")) {
            HeaderChunk hdr;
            if (len != sizeof(hdr) || reader.readn(reinterpret_cast<uint8_t *>(&hdr), sizeof(hdr)) != sizeof(hdr)) return IMAGE_ERROR::CORRUPT;
            st.width = hdr.width; st.height = hdr.height;
            st.depth = hdr.depth; st.ctype = hdr.colorType; st.interlace = hdr.interlace;
            haveHeader = true;
            bool depthOk = false;
            switch (st.ctype) {
            case 0: st.channels = 1; depthOk = st.depth == 1 || st.depth == 2 || st.depth == 4 || st.depth == 8 || st.depth == 16; break;
            case 2: st.channels = 3; depthOk = st.depth == 8 || st.depth == 16; break;
            case 3: st.channels = 1; depthOk = st.depth == 1 || st.depth == 2 || st.depth == 4 || st.depth == 8; break;
            case 4: st.channels = 2; depthOk = st.depth == 8 || st.depth == 16; break;
            case 6: st.channels = 4; depthOk = st.depth == 8 || st.depth == 16; break;
            }
            if (!depthOk || hdr.compression != 0 || hdr.filterMethod != 0 || st.interlace > 1 || !st.width || !st.height || st.width > 65535 || st.height > 65535)
                return IMAGE_ERROR::CORRUPT;
            if (static_cast<size_t>(st.width) * st.height > kMaxSourcePixels) return IMAGE_ERROR::TOO_LARGE;
            st.bitsPerPixel = st.channels * st.depth;
            st.bytesPerPixel = st.bitsPerPixel >= 8 ? st.bitsPerPixel / 8 : 1;
            reader.skip(4);
        } else if (chunk_is(chunk, "PLTE")) {
            if (len > 768 || len % 3) return IMAGE_ERROR::CORRUPT;
            if (reader.readn(st.pal, len) != len) return IMAGE_ERROR::TRUNCATED;
            st.palCount = len / 3;
            reader.skip(4);
        } else if (chunk_is(chunk, "tRNS")) {
            uint8_t tbuf[256];
            uint32_t keep = len > 256 ? 256 : len;
            if (reader.readn(tbuf, keep) != keep) return IMAGE_ERROR::TRUNCATED;
            if (len > keep) reader.skip(len - keep);
            if (st.ctype == 3) {
                memcpy(st.palAlpha, tbuf, keep);
            } else if (st.ctype == 0 && keep >= 2) {
                st.hasTrnsKey = true;
                KeyTrns key = {};
                memcpy(&key, tbuf, sizeof(uint16_t));
                st.trnsKey[0] = key.value[0];
            } else if (st.ctype == 2 && keep >= 6) {
                st.hasTrnsKey = true;
                KeyTrns key = {};
                memcpy(&key, tbuf, sizeof(key));
                for (int chan = 0; chan < 3; chan++) st.trnsKey[chan] = key.value[chan];
            }
            reader.skip(4);
        } else if (chunk_is(chunk, "IDAT")) {
            if (!haveHeader) return IMAGE_ERROR::CORRUPT;
            *idatLength = len;
            return IMAGE_ERROR::NONE;
        } else if (chunk_is(chunk, "IEND")) {
            return IMAGE_ERROR::CORRUPT;
        } else {  // unknown/ancillary: read and discard
            if (reader.skip(static_cast<size_t>(len) + 4) != static_cast<size_t>(len) + 4) return IMAGE_ERROR::TRUNCATED;
        }
    }
}
}  // namespace

IMAGE_ERROR PNGDecoder::decode(ImageReader &reader, RowSink &sink)
{
    PNGState st;
    memset(&st, 0, sizeof(st));
    st.sink = &sink;
    memset(st.palAlpha, 255, sizeof(st.palAlpha));

    uint8_t sig[8];
    if (reader.readn(sig, sizeof(sig)) != sizeof(sig)) return IMAGE_ERROR::TRUNCATED;
    size_t chunkRem = 0;
    IMAGE_ERROR result = read_leading_chunks(reader, st, &chunkRem);
    if (result != IMAGE_ERROR::NONE) return result;

    int destW, destH;
    result = sink.plan(st.width, st.height, &destW, &destH);
    if (result != IMAGE_ERROR::NONE) return result;
    if (st.interlace && static_cast<size_t>(st.width) * st.height * 3 > kMaxInterlaceBytes) return IMAGE_ERROR::TOO_LARGE;

    st.strideMax = (static_cast<size_t>(st.width) * st.bitsPerPixel + 7) / 8;
    ImageBuffer<uint8_t> prevLine = image_buffer<uint8_t>(st.strideMax + 1);
    ImageBuffer<uint8_t> curLine = image_buffer<uint8_t>(st.strideMax + 1);
    ImageBuffer<uint8_t> rgbRow = image_buffer<uint8_t>(static_cast<size_t>(st.width) * 3);
    ImageBuffer<uint8_t> dict = image_buffer<uint8_t>(kDictSize);
    // sized as on the device: the host miniz struct is smaller than the ROM one
    ImageBuffer<uint8_t> inflateState = image_buffer<uint8_t>(sizeof(tinfl_decompressor) > kTinflRomBytes ? sizeof(tinfl_decompressor) : kTinflRomBytes);
    if (!prevLine || !curLine || !rgbRow || !dict || !inflateState) return IMAGE_ERROR::NO_MEMORY;
    st.prev = prevLine.get();
    st.cur = curLine.get();
    st.rgb = rgbRow.get();
    tinfl_decompressor *inf = reinterpret_cast<tinfl_decompressor *>(inflateState.get());
    ImageBuffer<uint8_t> fullFrame;
    if (st.interlace) {
        fullFrame = image_buffer<uint8_t>(static_cast<size_t>(st.width) * st.height * 3);
        if (!fullFrame) return IMAGE_ERROR::NO_MEMORY;
        st.full = fullFrame.get();
        next_pass(st);
    } else {
        st.passW = st.width; st.passH = st.height; st.passY = 0;
        st.passStride = st.strideMax;
    }
    result = sink.begin(st.width, st.height);
    if (result != IMAGE_ERROR::NONE) return result;

    tinfl_init(inf);
    size_t dictOfs = 0;
    while (!st.finished) {
        if (chunkRem == 0) {  // next IDAT?
            ChunkHeader chunk;
            reader.skip(4);  // CRC (ignored)
            if (reader.readn(reinterpret_cast<uint8_t *>(&chunk), sizeof(chunk)) != sizeof(chunk) || !chunk_is(chunk, "IDAT"))
                return IMAGE_ERROR::TRUNCATED;
            chunkRem = chunk.length;
            continue;
        }
        size_t avail;
        const uint8_t *in = reader.window(&avail);
        if (!avail) return IMAGE_ERROR::TRUNCATED;
        if (avail > chunkRem) avail = chunkRem;
        size_t inSize = avail, outSize = kDictSize - dictOfs;
        tinfl_status status = tinfl_decompress(inf, in, &inSize, dict.get(), dict.get() + dictOfs, &outSize,
                                               TINFL_FLAG_PARSE_ZLIB_HEADER | TINFL_FLAG_HAS_MORE_INPUT);
        reader.consume(inSize);
        chunkRem -= inSize;
        feed(st, dict.get() + dictOfs, outSize);
        dictOfs = (dictOfs + outSize) & (kDictSize - 1);
        if (st.err != IMAGE_ERROR::NONE) return st.err;
        if (status < 0) return IMAGE_ERROR::CORRUPT;
        if (status == TINFL_STATUS_DONE && !st.finished) return IMAGE_ERROR::TRUNCATED;
    }
    if (st.interlace) {
        for (uint32_t row = 0; row < st.height; row++) {
            result = sink.row(row, st.full + static_cast<size_t>(row) * st.width * 3);
            if (result != IMAGE_ERROR::NONE) return result;
        }
    }
    return sink.end();
}
