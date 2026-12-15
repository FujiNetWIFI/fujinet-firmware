// Only the keptSize x keptSize low-frequency coefficients of every block are kept (int16);
// the rest are decoded to stay in sync with the bitstream and dropped.
#include "JPEGReducedDecoder.h"

#include "ImageLimits.h"
#include "ImageMemory.h"
#include "global_types.h"

#include <cmath>
#include <cstring>

namespace
{
int read_u16be(const uint8_t *ptr)
{
    u16be_t value;
    memcpy(&value, ptr, sizeof(value));
    return value;
}

// Zigzag index to natural (row-major, row = vertical frequency) index. Padded so a corrupt
// run length cannot index past the end.
const uint8_t kZigzagToNatural[64 + 16] = {
    0,  1,  8,  16, 9,  2,  3,  10, 17, 24, 32, 25, 18, 11, 4,  5,  12, 19, 26, 33,
    40, 48, 41, 34, 27, 20, 13, 6,  7,  14, 21, 28, 35, 42, 49, 56, 57, 50, 43, 36,
    29, 22, 15, 23, 30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54,
    47, 55, 62, 63, 63, 63, 63, 63, 63, 63, 63, 63, 63, 63, 63, 63, 63, 63};

struct HuffmanTable
{
    bool valid;
    int valueCount;
    uint16_t lookup[512]; // (length << 8) | symbol for codes of <= 9 bits, 0 = use slow path
    int32_t maxCode[18];
    int32_t valueOffset[17];
    uint8_t values[256];
};

IMAGE_ERROR build_huffman_table(HuffmanTable &tbl, const uint8_t *bits /*16 counts*/,
                                const uint8_t *values, int nvals)
{
    memset(&tbl, 0, sizeof(tbl));
    int total = 0;
    for (int len = 0; len < 16; len++)
        total += bits[len];
    if (total != nvals || total > 256)
        return IMAGE_ERROR::CORRUPT;
    memcpy(tbl.values, values, total);
    tbl.valueCount = total;
    int code = 0;
    int idx = 0;
    for (int len = 1; len <= 16; len++)
    {
        int count = bits[len - 1];
        tbl.valueOffset[len] = idx - code;
        if (code + count > (1 << len))
            return IMAGE_ERROR::CORRUPT; // over-subscribed
        for (int compIdx = 0; compIdx < count; compIdx++)
        {
            if (len <= 9)
            {
                int base = (code + compIdx) << (9 - len);
                for (int fill = 0; fill < (1 << (9 - len)); fill++)
                    tbl.lookup[base + fill] =
                        static_cast<uint16_t>((len << 8) | values[idx + compIdx]);
            }
        }
        idx += count;
        code += count;
        tbl.maxCode[len] = count ? code - 1 : -1;
        code <<= 1;
    }
    tbl.maxCode[17] = 0x7FFFFFFF;
    tbl.valid = true;
    return IMAGE_ERROR::NONE;
}

// Entropy-coded segment reader (handles FF00 stuffing, fill bytes, markers).
class BitReader
{
public:
    explicit BitReader(ImageReader &reader) : _reader(reader) {}
    void release() // hand the window back to the ImageReader
    {
        _reader.consume(_cursor - _base);
        _cursor = nullptr;
        _end = nullptr;
        _base = nullptr;
    }
    int raw_byte()
    {
        if (_cursor == _end)
        {
            _reader.consume(_end - _base);
            size_t avail;
            _base = _reader.window(&avail);
            _cursor = _base;
            _end = _cursor + avail;
            if (!avail)
                return -1;
        }
        return *_cursor++;
    }
    void reset()
    {
        bitBuffer = 0;
        bitCount = 0;
        zeroBits = 0;
    }
    bool exhausted() const { return zeroBits > 0 && bitCount < zeroBits; }
    void fill()
    {
        while (bitCount <= 24)
        {
            uint32_t byte = 0;
            if (marker || eof)
            {
                zeroBits += 8;
            }
            else
            {
                int raw = raw_byte();
                if (raw < 0)
                {
                    eof = true;
                    zeroBits += 8;
                }
                else if (raw == 0xFF)
                {
                    int next;
                    do
                    {
                        next = raw_byte();
                    } while (next == 0xFF);
                    if (next == 0)
                        byte = 0xFF;
                    else if (next < 0)
                    {
                        eof = true;
                        zeroBits += 8;
                    }
                    else
                    {
                        marker = next;
                        zeroBits += 8;
                    }
                }
                else
                {
                    byte = static_cast<uint32_t>(raw);
                }
            }
            bitBuffer |= byte << (24 - bitCount);
            bitCount += 8;
        }
    }
    int get_bits(int num) // 0..16
    {
        if (!num)
            return 0;
        if (bitCount < num)
            fill();
        int val = static_cast<int>(bitBuffer >> (32 - num));
        bitBuffer <<= num;
        bitCount -= num;
        return val;
    }
    int get_bit() { return get_bits(1); }
    int decode(const HuffmanTable &tbl)
    {
        if (bitCount < 16)
            fill();
        uint16_t entry = tbl.lookup[bitBuffer >> 23];
        if (entry)
        {
            bitBuffer <<= entry >> 8;
            bitCount -= entry >> 8;
            return entry & 255;
        }
        for (int len = 10; len <= 16; len++)
        {
            int32_t code = static_cast<int32_t>(bitBuffer >> (32 - len));
            if (code <= tbl.maxCode[len])
            {
                int idx = code + tbl.valueOffset[len];
                if (idx < 0 || idx >= tbl.valueCount)
                    return -1;
                bitBuffer <<= len;
                bitCount -= len;
                return tbl.values[idx];
            }
        }
        return -1;
    }
    // Next marker in the byte stream (after the entropy data); -1 at EOF.
    int find_marker()
    {
        if (marker)
        {
            int found = marker;
            marker = 0;
            return found;
        }
        for (;;)
        {
            int raw = raw_byte();
            if (raw < 0)
            {
                eof = true;
                return -1;
            }
            if (raw != 0xFF)
                continue;
            int next;
            do
            {
                next = raw_byte();
            } while (next == 0xFF);
            if (next < 0)
            {
                eof = true;
                return -1;
            }
            if (next != 0)
                return next;
        }
    }
    uint32_t bitBuffer = 0;
    int bitCount = 0;
    int zeroBits = 0;
    int marker = 0;
    bool eof = false;

private:
    ImageReader &_reader;
    const uint8_t *_cursor = nullptr;
    const uint8_t *_end = nullptr;
    const uint8_t *_base = nullptr;
};

inline int extend(int val, int bitCount)
{
    const int half = 1 << (bitCount - 1);
    return val < half ? val - (1 << bitCount) + 1 : val;
}
inline uint8_t clamp8(float val)
{
    float rounded = floorf(val + 0.5f);
    return rounded < 0 ? 0 : (rounded > 255 ? 255 : static_cast<uint8_t>(rounded));
}

struct Comp
{
    int compId = 0;
    int horizSamp = 0;
    int vertSamp = 0;
    int quantTable = 0;
    // Block grid padded to whole MCUs
    int paddedBlocksX = 0;
    int paddedBlocksY = 0;
    // Blocks that cover the component; the extent of a non-interleaved scan
    int coveredBlocksX = 0;
    int coveredBlocksY = 0;
    ImageBuffer<int16_t> coef; // _keptCount per block
    // Bit z is set once zigzag coefficient z has been nonzero
    ImageBuffer<uint64_t> historyBits;
    int rowBase = 0; // first block row held in coef
    bool quantReady = false;
    IMAGE_ERROR historyStatus = IMAGE_ERROR::NONE;
    float quantKept[64] = {}; // dequantizer for the kept coefficients
    int pred = 0;
    int dcTbl = 0;
    int acTbl = 0;
    // Samples of the current MCU row: vertSamp * keptSize rows of paddedBlocksX * keptSize
    ImageBuffer<uint8_t> rowSamples;
};

enum class SCAN_MODE
{
    SEQ,
    DC_FIRST,
    DC_REFINE,
    AC_FIRST,
    AC_REFINE
};

class JPEGReducedJob
{
public:
    JPEGReducedJob(ImageReader &reader, RowSink &sink)
        : _reader(reader), _bitReader(reader), _sink(sink)
    {
    }
    bool rowsComplete() const { return _rowsComplete; }
    IMAGE_ERROR run();

private:
    struct ScanHeader
    {
        int compCount;
        int specStart;
        int specEnd;
        int approxHigh;
        int approxLow;
        Comp *comps[4];
    };
    IMAGE_ERROR parse_sof(int marker, int len);
    IMAGE_ERROR parse_dqt(int len);
    IMAGE_ERROR parse_dht(int len);
    IMAGE_ERROR handle_sos(int len, int *pending);
    IMAGE_ERROR first_scan_setup(const ScanHeader &scan);
    IMAGE_ERROR decode_scan(const ScanHeader &scan);
    IMAGE_ERROR decode_block(Comp &cmp, int16_t *block, uint64_t *historyPtr, SCAN_MODE mode,
                             const ScanHeader &scan);
    IMAGE_ERROR restart();
    void clear_mcu_row(int mcuLine);
    int finish_scan();
    IMAGE_ERROR emit_mcu_row(int mcuRow);
    IMAGE_ERROR output_all();
    void idct_block(const int16_t *block, const float *quantKept, uint8_t *out, int stride);
    int16_t *block_ptr(Comp &cmp, int blockX, int blockY)
    {
        return cmp.coef.get() +
               (static_cast<size_t>(blockY - cmp.rowBase) * cmp.paddedBlocksX + blockX) *
                   _keptCount;
    }
    uint64_t *history_ptr(Comp &cmp, int blockX, int blockY)
    {
        return cmp.historyBits ? cmp.historyBits.get() +
                                     static_cast<size_t>(blockY) * cmp.paddedBlocksX + blockX
                               : nullptr;
    }
    void set_kept_size(int newSize);
    size_t coef_budget(int newSize) const;

    ImageReader &_reader;
    BitReader _bitReader;
    RowSink &_sink;
    ImageBuffer<HuffmanTable> _huffTables; // [0..3] DC, [4..7] AC
    uint16_t _quantTables[4][64];          // natural order
    bool _quantValid[4] = {};
    uint8_t _segment[2048];
    int _restartInterval = 0;
    int _eobRun = 0;
    bool _haveFrame = false;
    bool _progressive = false;
    bool _started = false;
    bool _streaming = false;
    bool _outputDone = false;
    bool _truncated = false;
    bool _damaged = false;
    int _width = 0;
    int _height = 0;
    int _compCount = 0;
    int _maxHorizSamp = 1;
    int _maxVertSamp = 1;
    int _mcuCols = 0;
    int _mcuRows = 0;
    int _outW = 0;
    int _outH = 0;
    int _destW = 0;
    int _destH = 0;
    int _keptSize = 8;   // k of the k/8 reduction
    int _keptCount = 64; // _keptSize squared
    int8_t _keep[64];    // zigzag index to index in the kept block, or -1
    float _cosTable[8][8];
    Comp _comp[3];
    ImageBuffer<uint8_t> _rgbRow;
    bool _rowsComplete = false;
};

void JPEGReducedJob::set_kept_size(int newSize)
{
    _keptSize = newSize;
    _keptCount = newSize * newSize;
    for (int zig = 0; zig < 64; zig++)
    {
        int nat = kZigzagToNatural[zig];
        int col = nat & 7;
        int row = nat >> 3;
        _keep[zig] =
            (col < newSize && row < newSize) ? static_cast<int8_t>(row * newSize + col) : -1;
    }
    const float piValue = 3.14159265358979f;
    for (int posX = 0; posX < newSize; posX++)
        for (int freq = 0; freq < newSize; freq++)
            _cosTable[posX][freq] = (freq == 0 ? 0.70710678f : 1.0f) *
                                    cosf((2 * posX + 1) * freq * piValue / (2.0f * newSize));
}

IMAGE_ERROR JPEGReducedJob::parse_sof(int marker, int len)
{
    if (_haveFrame)
    {
        return IMAGE_ERROR::CORRUPT;
    }
    if (marker == 0xC3 || (marker >= 0xC5 && marker <= 0xC7))
    {
        return IMAGE_ERROR::UNSUPPORTED;
    }
    if (marker >= 0xC9)
    {
        return IMAGE_ERROR::UNSUPPORTED;
    }
    if (len < 6 || len > static_cast<int>(sizeof(_segment)))
        return IMAGE_ERROR::CORRUPT;
    if (_reader.readn(_segment, len) != static_cast<size_t>(len))
    {
        _truncated = true;
        return IMAGE_ERROR::TRUNCATED;
    }
    int prec = _segment[0];
    _height = read_u16be(_segment + 1);
    _width = read_u16be(_segment + 3);
    int numComps = _segment[5];
    if (prec != 8)
    {
        return IMAGE_ERROR::UNSUPPORTED;
    }
    if (numComps == 4)
    {
        return IMAGE_ERROR::UNSUPPORTED;
    }
    if (numComps != 1 && numComps != 3)
    {
        return IMAGE_ERROR::UNSUPPORTED;
    }
    if (len != 6 + 3 * numComps || !_width || !_height)
    {
        return IMAGE_ERROR::CORRUPT;
    }
    _compCount = numComps;
    _progressive = marker == 0xC2;
    _maxHorizSamp = 1;
    _maxVertSamp = 1;
    for (int compIdx = 0; compIdx < numComps; compIdx++)
    {
        Comp &cmp = _comp[compIdx];
        cmp.compId = _segment[6 + 3 * compIdx];
        cmp.horizSamp = _segment[7 + 3 * compIdx] >> 4;
        cmp.vertSamp = _segment[7 + 3 * compIdx] & 15;
        cmp.quantTable = _segment[8 + 3 * compIdx];
        // A single-component MCU is one block whatever the declared factors
        if (numComps == 1)
        {
            cmp.horizSamp = 1;
            cmp.vertSamp = 1;
        }
        if (cmp.horizSamp < 1 || cmp.horizSamp > 4 || cmp.vertSamp < 1 || cmp.vertSamp > 4 ||
            cmp.quantTable > 3)
            return IMAGE_ERROR::CORRUPT;
        if (cmp.horizSamp > _maxHorizSamp)
            _maxHorizSamp = cmp.horizSamp;
        if (cmp.vertSamp > _maxVertSamp)
            _maxVertSamp = cmp.vertSamp;
    }
    for (int compIdx = 0; compIdx < numComps; compIdx++)
    {
        Comp &cmp = _comp[compIdx];
        if (_maxHorizSamp % cmp.horizSamp || _maxVertSamp % cmp.vertSamp)
        {
            return IMAGE_ERROR::UNSUPPORTED;
        }
    }
    _mcuCols = (_width + 8 * _maxHorizSamp - 1) / (8 * _maxHorizSamp);
    _mcuRows = (_height + 8 * _maxVertSamp - 1) / (8 * _maxVertSamp);
    for (int compIdx = 0; compIdx < numComps; compIdx++)
    {
        Comp &cmp = _comp[compIdx];
        cmp.paddedBlocksX = _mcuCols * cmp.horizSamp;
        cmp.paddedBlocksY = _mcuRows * cmp.vertSamp;
        cmp.coveredBlocksX =
            (((_width * cmp.horizSamp + _maxHorizSamp - 1) / _maxHorizSamp) + 7) / 8;
        cmp.coveredBlocksY =
            (((_height * cmp.vertSamp + _maxVertSamp - 1) / _maxVertSamp) + 7) / 8;
    }
    _haveFrame = true;
    IMAGE_ERROR err = _sink.plan(_width, _height, &_destW, &_destH);
    if (err != IMAGE_ERROR::NONE)
        return err;
    int chosenSize = 8;
    for (int cand = 1; cand <= 8; cand *= 2)
    {
        if ((_width * cand + 7) / 8 >= _destW && (_height * cand + 7) / 8 >= _destH)
        {
            chosenSize = cand;
            break;
        }
    }
    set_kept_size(chosenSize);
    return IMAGE_ERROR::NONE;
}

IMAGE_ERROR JPEGReducedJob::parse_dqt(int len)
{
    if (len > static_cast<int>(sizeof(_segment)))
    {
        _reader.skip(len);
        _damaged = true;
        return IMAGE_ERROR::NONE;
    }
    if (_reader.readn(_segment, len) != static_cast<size_t>(len))
    {
        _truncated = true;
        return IMAGE_ERROR::TRUNCATED;
    }
    int pos = 0;
    while (pos < len)
    {
        int prop = _segment[pos++];
        int prec = prop >> 4;
        int tableId = prop & 15;
        int need = prec ? 128 : 64;
        if (tableId > 3 || pos + need > len)
        {
            _damaged = true;
            return IMAGE_ERROR::NONE;
        }
        for (int zig = 0; zig < 64; zig++)
        {
            int val = prec ? read_u16be(_segment + pos + 2 * zig) : _segment[pos + zig];
            _quantTables[tableId][kZigzagToNatural[zig]] = static_cast<uint16_t>(val);
        }
        _quantValid[tableId] = true;
        pos += need;
    }
    return IMAGE_ERROR::NONE;
}

IMAGE_ERROR JPEGReducedJob::parse_dht(int len)
{
    if (len > static_cast<int>(sizeof(_segment)))
    {
        _reader.skip(len);
        _damaged = true;
        return IMAGE_ERROR::NONE;
    }
    if (_reader.readn(_segment, len) != static_cast<size_t>(len))
    {
        _truncated = true;
        return IMAGE_ERROR::TRUNCATED;
    }
    int pos = 0;
    while (pos + 17 <= len)
    {
        int prop = _segment[pos];
        int tableClass = prop >> 4;
        int tableId = prop & 15;
        const uint8_t *bits = _segment + pos + 1;
        int total = 0;
        for (int idx = 0; idx < 16; idx++)
            total += bits[idx];
        if (tableClass > 1 || tableId > 3 || pos + 17 + total > len || total > 256)
        {
            _damaged = true;
            return IMAGE_ERROR::NONE;
        }
        if (build_huffman_table(_huffTables[tableClass * 4 + tableId], bits,
                                _segment + pos + 17, total) != IMAGE_ERROR::NONE)
            _damaged = true;
        pos += 17 + total;
    }
    return IMAGE_ERROR::NONE;
}

size_t JPEGReducedJob::coef_budget(int newSize) const
{
    size_t total = 0;
    for (int compIdx = 0; compIdx < _compCount; compIdx++)
    {
        size_t blocks =
            static_cast<size_t>(_comp[compIdx].paddedBlocksX) * _comp[compIdx].paddedBlocksY;
        total += blocks * 2 * newSize * newSize;
        if (_progressive && newSize > 1 && newSize < 8)
            total += blocks * 8;
    }
    return total;
}

IMAGE_ERROR JPEGReducedJob::first_scan_setup(const ScanHeader &scan)
{
    _started = true;
    bool covers = scan.compCount == _compCount;
    _streaming = !_progressive && covers;
    if (!_streaming)
    {
        while (coef_budget(_keptSize) > kMaxJPEGCoefBytes && _keptSize > 1)
            set_kept_size(_keptSize / 2);
        if (coef_budget(_keptSize) > kMaxJPEGCoefBytes)
        {
            return IMAGE_ERROR::TOO_LARGE;
        }
    }
    _outW = (_width * _keptSize + 7) / 8;
    _outH = (_height * _keptSize + 7) / 8;
    for (int compIdx = 0; compIdx < _compCount; compIdx++)
    {
        Comp &cmp = _comp[compIdx];
        size_t blocks = _streaming
                            ? static_cast<size_t>(cmp.paddedBlocksX) * cmp.vertSamp
                            : static_cast<size_t>(cmp.paddedBlocksX) * cmp.paddedBlocksY;
        cmp.coef = image_buffer<int16_t>(blocks * _keptCount);
        if (!cmp.coef)
            return IMAGE_ERROR::NO_MEMORY;
    }
    return _sink.begin(_outW, _outH);
}

// Returns the marker that ended the entropy data (RSTs skipped), or -1.
int JPEGReducedJob::finish_scan()
{
    _bitReader.reset();
    int marker;
    do
    {
        marker = _bitReader.find_marker();
    } while (marker >= 0xD0 && marker <= 0xD7);
    _bitReader.release();
    return marker;
}

IMAGE_ERROR JPEGReducedJob::restart()
{
    _bitReader.reset();
    int marker = _bitReader.marker ? _bitReader.marker : _bitReader.find_marker();
    _bitReader.marker = 0;
    if (marker >= 0xD0 && marker <= 0xD7)
    {
        _eobRun = 0;
        for (auto &cmp : _comp)
            cmp.pred = 0;
        return IMAGE_ERROR::NONE;
    }
    _bitReader.marker =
        marker > 0 ? marker : 0; // premature marker: leave it for the segment loop
    return IMAGE_ERROR::CORRUPT;
}

// Streaming keeps one MCU row of coefficients; point it at mcuLine and zero it.
void JPEGReducedJob::clear_mcu_row(int mcuLine)
{
    for (int compIdx = 0; compIdx < _compCount; compIdx++)
    {
        Comp &cmp = _comp[compIdx];
        cmp.rowBase = mcuLine * cmp.vertSamp;
        memset(cmp.coef.get(), 0,
               static_cast<size_t>(cmp.paddedBlocksX) * cmp.vertSamp * _keptCount * 2);
    }
}

IMAGE_ERROR JPEGReducedJob::decode_block(Comp &cmp, int16_t *block, uint64_t *historyPtr,
                                         SCAN_MODE mode, const ScanHeader &scan)
{
    BitReader &bits = _bitReader;
    switch (mode)
    {
    case SCAN_MODE::SEQ: {
        int symbol = bits.decode(_huffTables[cmp.dcTbl]);
        if (symbol < 0 || symbol > 16)
            return IMAGE_ERROR::CORRUPT;
        int diff = symbol ? extend(bits.get_bits(symbol), symbol) : 0;
        cmp.pred += diff;
        block[0] = static_cast<int16_t>(cmp.pred);
        for (int zig = 1; zig < 64; zig++)
        {
            int runSize = bits.decode(_huffTables[4 + cmp.acTbl]);
            if (runSize < 0)
                return IMAGE_ERROR::CORRUPT;
            int run = runSize >> 4;
            int size = runSize & 15;
            if (!size)
            {
                if (run != 15)
                    break;
                zig += 15;
                continue;
            }
            zig += run;
            if (zig > 63)
                return IMAGE_ERROR::CORRUPT;
            int val = extend(bits.get_bits(size), size);
            int idx = _keep[zig];
            if (idx >= 0)
                block[idx] = static_cast<int16_t>(val);
        }
        return IMAGE_ERROR::NONE;
    }
    case SCAN_MODE::DC_FIRST: {
        int symbol = bits.decode(_huffTables[cmp.dcTbl]);
        if (symbol < 0 || symbol > 16)
            return IMAGE_ERROR::CORRUPT;
        int diff = symbol ? extend(bits.get_bits(symbol), symbol) : 0;
        cmp.pred += diff;
        block[0] = static_cast<int16_t>(cmp.pred * (1 << scan.approxLow));
        return IMAGE_ERROR::NONE;
    }
    case SCAN_MODE::DC_REFINE:
        if (bits.get_bit())
            block[0] = static_cast<int16_t>(block[0] | (1 << scan.approxLow));
        return IMAGE_ERROR::NONE;
    case SCAN_MODE::AC_FIRST: {
        if (_eobRun > 0)
        {
            _eobRun--;
            return IMAGE_ERROR::NONE;
        }
        for (int zig = scan.specStart; zig <= scan.specEnd; zig++)
        {
            int runSize = bits.decode(_huffTables[4 + cmp.acTbl]);
            if (runSize < 0)
                return IMAGE_ERROR::CORRUPT;
            int run = runSize >> 4;
            int size = runSize & 15;
            if (size)
            {
                zig += run;
                if (zig > 63)
                    return IMAGE_ERROR::CORRUPT;
                int val = extend(bits.get_bits(size), size) * (1 << scan.approxLow);
                int idx = _keep[zig];
                if (idx >= 0)
                    block[idx] = static_cast<int16_t>(val);
                if (historyPtr)
                    *historyPtr |= 1ull << zig;
            }
            else if (run == 15)
            {
                zig += 15;
            }
            else
            {
                _eobRun = 1 << run;
                if (run)
                    _eobRun += bits.get_bits(run);
                _eobRun--;
                break;
            }
        }
        return IMAGE_ERROR::NONE;
    }
    case SCAN_MODE::AC_REFINE: {
        const int plusOne = 1 << scan.approxLow;
        const int minusOne = -plusOne;
        uint64_t history = historyPtr ? *historyPtr : 0;
        auto is_nonzero = [&](int zig) {
            if (historyPtr)
                return ((history >> zig) & 1) != 0;
            int idx = _keep[zig];
            return idx >= 0 && block[idx] != 0; // k == 8: everything is stored
        };
        auto refine_coef = [&](int zig) {
            if (!bits.get_bit())
                return;
            int idx = _keep[zig];
            if (idx < 0)
                return;
            int coef = block[idx];
            if ((coef & plusOne) == 0)
                block[idx] =
                    static_cast<int16_t>(coef >= 0 ? coef + plusOne : coef + minusOne);
        };
        int zig = scan.specStart;
        if (_eobRun == 0)
        {
            for (; zig <= scan.specEnd; zig++)
            {
                int runSize = bits.decode(_huffTables[4 + cmp.acTbl]);
                if (runSize < 0)
                    return IMAGE_ERROR::CORRUPT;
                int run = runSize >> 4;
                int size = runSize & 15;
                int newVal = 0;
                if (size)
                {
                    if (size != 1)
                        return IMAGE_ERROR::CORRUPT;
                    newVal = bits.get_bit() ? plusOne : minusOne;
                }
                else if (run != 15)
                {
                    _eobRun = 1 << run;
                    if (run)
                        _eobRun += bits.get_bits(run);
                    break;
                }
                do
                {
                    if (is_nonzero(zig))
                        refine_coef(zig);
                    else if (--run < 0)
                        break;
                    zig++;
                } while (zig <= scan.specEnd);
                if (newVal && zig <= 63)
                {
                    int idx = _keep[zig];
                    if (idx >= 0)
                        block[idx] = static_cast<int16_t>(newVal);
                    if (historyPtr)
                    {
                        *historyPtr |= 1ull << zig;
                        history |= 1ull << zig;
                    }
                }
            }
        }
        if (_eobRun > 0)
        {
            for (; zig <= scan.specEnd; zig++)
                if (is_nonzero(zig))
                    refine_coef(zig);
            _eobRun--;
        }
        return IMAGE_ERROR::NONE;
    }
    }
    return IMAGE_ERROR::CORRUPT;
}

IMAGE_ERROR JPEGReducedJob::decode_scan(const ScanHeader &scan)
{
    SCAN_MODE mode = SCAN_MODE::SEQ;
    if (_progressive)
        mode = scan.specStart == 0
                   ? (scan.approxHigh == 0 ? SCAN_MODE::DC_FIRST : SCAN_MODE::DC_REFINE)
                   : (scan.approxHigh == 0 ? SCAN_MODE::AC_FIRST : SCAN_MODE::AC_REFINE);
    for (int scanIdx = 0; scanIdx < scan.compCount; scanIdx++)
    {
        Comp &cmp = *scan.comps[scanIdx];
        if (!cmp.quantReady)
        {
            const uint16_t *quantRow =
                _quantValid[cmp.quantTable] ? _quantTables[cmp.quantTable] : nullptr;
            for (int item = 0; item < _keptCount; item++)
                cmp.quantKept[item] =
                    quantRow ? quantRow[(item / _keptSize) * 8 + (item % _keptSize)] : 1.0f;
            cmp.quantReady = true;
        }
        bool needDc = mode == SCAN_MODE::SEQ || mode == SCAN_MODE::DC_FIRST;
        bool needAc = mode == SCAN_MODE::SEQ || mode == SCAN_MODE::AC_FIRST ||
                      mode == SCAN_MODE::AC_REFINE;
        if ((needDc && !_huffTables[cmp.dcTbl].valid) ||
            (needAc && !_huffTables[4 + cmp.acTbl].valid))
        {
            _damaged = true; // missing Huffman table: skip this scan's data
            return IMAGE_ERROR::NONE;
        }
    }
    // History bitmap for later refinement scans
    if (mode == SCAN_MODE::AC_FIRST && _keptSize > 1 && _keptSize < 8)
    {
        Comp &cmp = *scan.comps[0];
        if (!cmp.historyBits && cmp.historyStatus == IMAGE_ERROR::NONE)
        {
            cmp.historyBits = image_buffer<uint64_t>(static_cast<size_t>(cmp.paddedBlocksX) *
                                                     cmp.paddedBlocksY);
            if (!cmp.historyBits)
                cmp.historyStatus = IMAGE_ERROR::NO_MEMORY;
        }
    }
    _bitReader.reset();
    _eobRun = 0;
    for (auto &cmp : _comp)
        cmp.pred = 0;
    int mcusX;
    int mcusY;
    if (scan.compCount == 1)
    {
        mcusX = scan.comps[0]->coveredBlocksX;
        mcusY = scan.comps[0]->coveredBlocksY;
    }
    else
    {
        mcusX = _mcuCols;
        mcusY = _mcuRows;
    }
    long mcuCount = 0;
    for (int mcuLine = 0; mcuLine < mcusY; mcuLine++)
    {
        if (_streaming)
        {
            clear_mcu_row(mcuLine);
        }
        bool aborted = false;
        for (int mcuCol = 0; mcuCol < mcusX && !aborted; mcuCol++)
        {
            if (_restartInterval && mcuCount && mcuCount % _restartInterval == 0 &&
                restart() != IMAGE_ERROR::NONE)
            {
                aborted = true;
                break;
            }
            mcuCount++;
            if (scan.compCount == 1)
            {
                Comp &cmp = *scan.comps[0];
                if (decode_block(cmp, block_ptr(cmp, mcuCol, mcuLine),
                                 history_ptr(cmp, mcuCol, mcuLine), mode,
                                 scan) != IMAGE_ERROR::NONE)
                    aborted = true;
            }
            else
            {
                for (int scanIdx = 0; scanIdx < scan.compCount && !aborted; scanIdx++)
                {
                    Comp &cmp = *scan.comps[scanIdx];
                    for (int vert = 0; vert < cmp.vertSamp && !aborted; vert++)
                        for (int horiz = 0; horiz < cmp.horizSamp; horiz++)
                        {
                            int blockX = mcuCol * cmp.horizSamp + horiz;
                            int blockY = mcuLine * cmp.vertSamp + vert;
                            if (decode_block(cmp, block_ptr(cmp, blockX, blockY),
                                             history_ptr(cmp, blockX, blockY), mode,
                                             scan) != IMAGE_ERROR::NONE)
                            {
                                aborted = true;
                                break;
                            }
                        }
                }
            }
            if (_bitReader.exhausted())
                aborted = true;
        }
        if (aborted)
        {
            if (_bitReader.eof)
                _truncated = true;
            else
                _damaged = true;
            // Rows decoded so far are valid; the rest stay gray
            if (_streaming)
            {
                IMAGE_ERROR err = emit_mcu_row(mcuLine);
                if (err != IMAGE_ERROR::NONE)
                    return err;
                for (int rest = mcuLine + 1; rest < _mcuRows; rest++)
                {
                    clear_mcu_row(rest);
                    err = emit_mcu_row(rest);
                    if (err != IMAGE_ERROR::NONE)
                        return err;
                }
                _outputDone = true;
            }
            return IMAGE_ERROR::NONE;
        }
        if (_streaming)
        {
            IMAGE_ERROR err = emit_mcu_row(mcuLine);
            if (err != IMAGE_ERROR::NONE)
                return err;
        }
    }
    if (_streaming)
        _outputDone = true;
    return IMAGE_ERROR::NONE;
}

IMAGE_ERROR JPEGReducedJob::handle_sos(int len, int *pending)
{
    *pending = -1;
    if (!_haveFrame)
    {
        return IMAGE_ERROR::CORRUPT;
    }
    if (len < 4 || len > static_cast<int>(sizeof(_segment)))
    {
        _reader.skip(len);
        _damaged = true;
        return IMAGE_ERROR::NONE;
    }
    if (_reader.readn(_segment, len) != static_cast<size_t>(len))
    {
        _truncated = true;
        return IMAGE_ERROR::TRUNCATED;
    }
    ScanHeader scan;
    memset(&scan, 0, sizeof(scan));
    scan.compCount = _segment[0];
    if (scan.compCount < 1 || scan.compCount > _compCount || len != 1 + 2 * scan.compCount + 3)
    {
        _damaged = true;
        return IMAGE_ERROR::NONE;
    }
    for (int scanIdx = 0; scanIdx < scan.compCount; scanIdx++)
    {
        int compId = _segment[1 + 2 * scanIdx];
        int tableSel = _segment[2 + 2 * scanIdx];
        Comp *cmp = nullptr;
        for (int compIdx = 0; compIdx < _compCount; compIdx++)
            if (_comp[compIdx].compId == compId)
                cmp = &_comp[compIdx];
        if (!cmp)
        {
            _damaged = true;
            return IMAGE_ERROR::NONE;
        }
        for (int prev = 0; prev < scanIdx; prev++)
            if (scan.comps[prev] == cmp)
            {
                _damaged = true;
                return IMAGE_ERROR::NONE;
            }
        cmp->dcTbl = (tableSel >> 4) & 3;
        cmp->acTbl = tableSel & 3;
        scan.comps[scanIdx] = cmp;
    }
    scan.specStart = _segment[1 + 2 * scan.compCount];
    scan.specEnd = _segment[2 + 2 * scan.compCount];
    scan.approxHigh = _segment[3 + 2 * scan.compCount] >> 4;
    scan.approxLow = _segment[3 + 2 * scan.compCount] & 15;
    if (_progressive)
    {
        bool scanValid = scan.approxLow <= 13 && scan.specStart <= 63 && scan.specEnd <= 63 &&
                         scan.specEnd >= scan.specStart &&
                         (scan.specStart > 0 ? scan.compCount == 1 : scan.specEnd == 0);
        if (!scanValid)
        {
            _damaged = true;
            return IMAGE_ERROR::NONE;
        }
    }
    if (_outputDone)
        return IMAGE_ERROR::NONE;
    if (!_started)
    {
        IMAGE_ERROR err = first_scan_setup(scan);
        if (err != IMAGE_ERROR::NONE)
            return err;
    }
    // Scans that cannot change the kept coefficients are skipped without Huffman decoding.
    bool skip = false;
    if (_progressive && scan.specStart > 0)
    {
        if (_keptSize == 1)
            skip = true;
        else if (scan.approxHigh > 0 && (_keptSize < 8 && !scan.comps[0]->historyBits))
            skip = true;
    }
    if (!skip)
    {
        IMAGE_ERROR err = decode_scan(scan);
        if (err != IMAGE_ERROR::NONE)
            return err;
    }
    *pending = finish_scan();
    if (*pending < 0 && _bitReader.eof)
        _truncated = true;
    return IMAGE_ERROR::NONE;
}

void JPEGReducedJob::idct_block(const int16_t *block, const float *quantKept, uint8_t *out,
                                int stride)
{
    const int keptSize = _keptSize;
    if (keptSize == 1)
    {
        out[0] = clamp8(block[0] * quantKept[0] * 0.125f + 128.0f);
        return;
    }
    bool acZero = true;
    for (int item = 1; item < _keptCount; item++)
        if (block[item])
        {
            acZero = false;
            break;
        }
    if (acZero)
    {
        uint8_t val = clamp8(block[0] * quantKept[0] * 0.125f + 128.0f);
        for (int posY = 0; posY < keptSize; posY++)
            memset(out + posY * stride, val, keptSize);
        return;
    }
    float coefs[64];
    float temp[64];
    for (int item = 0; item < _keptCount; item++)
        coefs[item] = block[item] * quantKept[item];
    for (int row = 0; row < keptSize; row++)
        for (int posX = 0; posX < keptSize; posX++)
        {
            float sum = 0;
            for (int freq = 0; freq < keptSize; freq++)
                sum += _cosTable[posX][freq] * coefs[row * keptSize + freq];
            temp[row * keptSize + posX] = sum;
        }
    for (int posX = 0; posX < keptSize; posX++)
        for (int posY = 0; posY < keptSize; posY++)
        {
            float sum = 0;
            for (int row = 0; row < keptSize; row++)
                sum += _cosTable[posY][row] * temp[row * keptSize + posX];
            out[posY * stride + posX] = clamp8(0.25f * sum + 128.0f);
        }
}

IMAGE_ERROR JPEGReducedJob::emit_mcu_row(int mcuRow)
{
    const int keptSize = _keptSize;
    if (!_rgbRow)
    {
        _rgbRow = image_buffer<uint8_t>(static_cast<size_t>(_outW) * 3);
        if (!_rgbRow)
            return IMAGE_ERROR::NO_MEMORY;
    }
    for (int compIdx = 0; compIdx < _compCount; compIdx++)
    {
        Comp &cmp = _comp[compIdx];
        // A component that never appeared in a scan is flat gray from zero coefficients
        if (!cmp.quantReady)
        {
            for (int item = 0; item < _keptCount; item++)
                cmp.quantKept[item] = 1.0f;
            cmp.quantReady = true;
        }
        if (!cmp.rowSamples)
        {
            cmp.rowSamples = image_buffer<uint8_t>(static_cast<size_t>(cmp.vertSamp) *
                                                   keptSize * cmp.paddedBlocksX * keptSize);
            if (!cmp.rowSamples)
                return IMAGE_ERROR::NO_MEMORY;
        }
        int rowWidth = cmp.paddedBlocksX * keptSize;
        for (int vert = 0; vert < cmp.vertSamp; vert++)
            for (int blockX = 0; blockX < cmp.paddedBlocksX; blockX++)
                idct_block(block_ptr(cmp, blockX, mcuRow * cmp.vertSamp + vert), cmp.quantKept,
                           cmp.rowSamples.get() +
                               static_cast<size_t>(vert) * keptSize * rowWidth +
                               blockX * keptSize,
                           rowWidth);
    }
    int firstRow = mcuRow * _maxVertSamp * keptSize;
    int endRow = firstRow + _maxVertSamp * keptSize;
    if (endRow > _outH)
        endRow = _outH;
    for (int posY = firstRow; posY < endRow; posY++)
    {
        int rowInMcu = posY - firstRow;
        uint8_t *dst = _rgbRow.get();
        if (_compCount == 1)
        {
            const uint8_t *luma = _comp[0].rowSamples.get() + static_cast<size_t>(rowInMcu) *
                                                                  _comp[0].paddedBlocksX *
                                                                  keptSize;
            for (int posX = 0; posX < _outW; posX++, dst += 3)
            {
                dst[0] = luma[posX];
                dst[1] = luma[posX];
                dst[2] = luma[posX];
            }
        }
        else
        {
            const uint8_t *rowPtr[3];
            int stepX[3];
            for (int compIdx = 0; compIdx < 3; compIdx++)
            {
                int rowDivisor = _maxVertSamp / _comp[compIdx].vertSamp;
                stepX[compIdx] = _maxHorizSamp / _comp[compIdx].horizSamp;
                rowPtr[compIdx] = _comp[compIdx].rowSamples.get() +
                                  static_cast<size_t>(rowInMcu / rowDivisor) *
                                      _comp[compIdx].paddedBlocksX * keptSize;
            }
            for (int posX = 0; posX < _outW; posX++, dst += 3)
            {
                int luma = rowPtr[0][posX / stepX[0]];
                int chromaBlue = rowPtr[1][posX / stepX[1]] - 128;
                int chromaRed = rowPtr[2][posX / stepX[2]] - 128;
                int red = luma + ((91881 * chromaRed + 32768) >> 16);
                int green = luma + ((-22554 * chromaBlue - 46802 * chromaRed + 32768) >> 16);
                int blue = luma + ((116130 * chromaBlue + 32768) >> 16);
                dst[0] = static_cast<uint8_t>(red < 0 ? 0 : (red > 255 ? 255 : red));
                dst[1] = static_cast<uint8_t>(green < 0 ? 0 : (green > 255 ? 255 : green));
                dst[2] = static_cast<uint8_t>(blue < 0 ? 0 : (blue > 255 ? 255 : blue));
            }
        }
        IMAGE_ERROR err = _sink.row(posY, _rgbRow.get());
        if (err != IMAGE_ERROR::NONE)
            return err;
    }
    return IMAGE_ERROR::NONE;
}

IMAGE_ERROR JPEGReducedJob::output_all()
{
    for (int mcuLine = 0; mcuLine < _mcuRows; mcuLine++)
    {
        IMAGE_ERROR err = emit_mcu_row(mcuLine);
        if (err != IMAGE_ERROR::NONE)
            return err;
    }
    return IMAGE_ERROR::NONE;
}

IMAGE_ERROR JPEGReducedJob::run()
{
    _huffTables = image_buffer<HuffmanTable>(8);
    if (!_huffTables)
        return IMAGE_ERROR::NO_MEMORY;
    uint8_t soi[2];
    if (_reader.readn(soi, 2) != 2 || soi[0] != 0xFF || soi[1] != 0xD8)
        return IMAGE_ERROR::CORRUPT;
    int pending = -1;
    for (;;)
    {
        int marker = pending;
        pending = -1;
        if (marker < 0)
        {
            if (_bitReader.eof)
            {
                _truncated = true;
                break;
            }
            int raw;
            for (;;)
            {
                raw = _reader.get();
                if (raw < 0)
                {
                    marker = -1;
                    break;
                }
                if (raw != 0xFF)
                    continue;
                do
                {
                    raw = _reader.get();
                } while (raw == 0xFF);
                if (raw < 0)
                {
                    marker = -1;
                    break;
                }
                if (raw == 0)
                    continue;
                marker = raw;
                break;
            }
            if (marker < 0)
            {
                _truncated = true;
                break;
            }
        }
        if (marker == 0xD9)
            break;
        if (marker == 0xD8 || marker == 0x01 || (marker >= 0xD0 && marker <= 0xD7))
            continue;
        uint8_t lenBytes[2];
        if (_reader.readn(lenBytes, 2) != 2)
        {
            _truncated = true;
            break;
        }
        int len = read_u16be(lenBytes) - 2;
        if (len < 0)
        {
            _damaged = true;
            continue;
        }
        IMAGE_ERROR err = IMAGE_ERROR::NONE;
        if (marker == 0xDA)
        {
            err = handle_sos(len, &pending);
            if (_outputDone)
                break;
        }
        else if (marker == 0xDB)
        {
            err = parse_dqt(len);
        }
        else if (marker == 0xC4)
        {
            err = parse_dht(len);
        }
        else if (marker == 0xDD)
        {
            if (len >= 2)
            {
                uint8_t interval[2];
                if (_reader.readn(interval, 2) != 2)
                {
                    _truncated = true;
                    break;
                }
                _restartInterval = read_u16be(interval);
                if (len > 2)
                    _reader.skip(len - 2);
            }
            else
            {
                _reader.skip(len);
            }
        }
        else if (marker >= 0xC0 && marker <= 0xCF && marker != 0xC4 && marker != 0xC8 &&
                 marker != 0xCC)
        {
            err = parse_sof(marker, len);
        }
        else
        {
            if (_reader.skip(len) != static_cast<size_t>(len))
            {
                _truncated = true;
                break;
            }
        }
        if (err == IMAGE_ERROR::TRUNCATED)
            break;
        if (err != IMAGE_ERROR::NONE)
            return err;
    }
    if (!_haveFrame || !_started)
        return _truncated ? IMAGE_ERROR::TRUNCATED : IMAGE_ERROR::CORRUPT;
    if (!_outputDone)
    {
        IMAGE_ERROR err = output_all();
        if (err != IMAGE_ERROR::NONE)
            return err;
    }
    _rowsComplete = true;
    IMAGE_ERROR endErr = _sink.end();
    if (endErr != IMAGE_ERROR::NONE)
        return endErr;
    if (_truncated)
        return IMAGE_ERROR::TRUNCATED;
    if (_damaged)
        return IMAGE_ERROR::CORRUPT;
    return IMAGE_ERROR::NONE;
}
} // namespace

IMAGE_ERROR JPEGReducedDecoder::decode(ImageReader &reader, RowSink &sink)
{
    JPEGReducedJob job(reader, sink);
    IMAGE_ERROR error = job.run();
    _rowsComplete = job.rowsComplete();
    return error;
}
