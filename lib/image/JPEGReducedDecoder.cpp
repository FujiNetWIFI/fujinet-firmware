// Only the keptSize x keptSize low-frequency coefficients of every block are kept (int16);
// the rest are decoded to stay in sync with the bitstream and dropped.
#include "JPEGReducedDecoder.h"

#include "ImageLimits.h"
#include "ImageMemory.h"
#include "JPEGMarker.h"
#include "YCC.h"
#include "global_types.h"

#include <cmath>
#include <cstring>

namespace
{
constexpr size_t kSegmentBytes = 2048;
constexpr int kQuantTableCount = 4;
constexpr int kQuantTableEntries = 64;
constexpr int kHuffmanTableCount = 8; // [0..3] DC, [4..7] AC
constexpr int kACTableBase = 4;
constexpr size_t kMinScanBytes = 4;

struct __attribute__((packed)) FrameHeader
{
    uint8_t precision;
    u16be_t height;
    u16be_t width;
    uint8_t compCount;
};

struct __attribute__((packed)) FrameComponent
{
    uint8_t compId;
    uint8_t sampling; // horizontal factor in the high nibble
    uint8_t quantTable;
};

struct __attribute__((packed)) ScanComponent
{
    uint8_t compId;
    uint8_t tableSel; // DC table in the high nibble
};

struct __attribute__((packed)) ScanTail
{
    uint8_t specStart;
    uint8_t specEnd;
    uint8_t approx; // high nibble is the previous bit position
};

struct __attribute__((packed)) RestartInterval
{ u16be_t interval; };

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
    void reset()
    {
        bitBuffer = 0;
        bitCount = 0;
        zeroBits = 0;
    }
    bool is_exhausted() const { return zeroBits > 0 && bitCount < zeroBits; }
    void fill()
    {
        while (bitCount <= 24)
        {
            uint32_t byte = 0;
            if (marker != JPEG_MARKER::NONE || eof)
                zeroBits += 8;
            else
                byte = entropy_byte();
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
    // Next marker in the byte stream (after the entropy data); END_OF_STREAM at the end.
    JPEG_MARKER find_marker()
    {
        if (marker != JPEG_MARKER::NONE)
        {
            JPEG_MARKER found = marker;
            marker = JPEG_MARKER::NONE;
            return found;
        }
        JPEG_MARKER found = next_marker(_reader);
        if (found == JPEG_MARKER::END_OF_STREAM)
            eof = true;
        return found;
    }
    uint32_t bitBuffer = 0;
    int bitCount = 0;
    int zeroBits = 0;
    JPEG_MARKER marker = JPEG_MARKER::NONE;
    bool eof = false;

private:
    // The next data byte; a marker or the end of the stream reads as zero bits.
    uint32_t entropy_byte()
    {
        int raw = _reader.get();
        if (raw < 0)
        {
            eof = true;
            zeroBits += 8;
            return 0;
        }
        if (raw != kJPEGMarkerPrefix)
            return static_cast<uint32_t>(raw);
        JPEG_MARKER next = read_marker_after_prefix(_reader);
        if (next == JPEG_MARKER::NONE)
            return kJPEGMarkerPrefix;
        if (next == JPEG_MARKER::END_OF_STREAM)
            eof = true;
        else
            marker = next;
        zeroBits += 8;
        return 0;
    }

    ImageReader &_reader;
};

inline int extend(int val, int bitCount)
{
    const int half = 1 << (bitCount - 1);
    return val < half ? val - (1 << bitCount) + 1 : val;
}

bool is_unsupported_sof(JPEG_MARKER marker)
{
    return marker == JPEG_MARKER::SOF3 ||
           (marker >= JPEG_MARKER::SOF5 && marker <= JPEG_MARKER::SOF7) ||
           marker >= JPEG_MARKER::SOF9;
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

struct ScanHeader
{
    int compCount;
    int specStart;
    int specEnd;
    int approxHigh;
    int approxLow;
    Comp *comps[4];
};

class JPEGReducedJob
{
public:
    JPEGReducedJob(ImageReader &reader, RowSink &sink)
        : _reader(reader), _bitReader(reader), _sink(sink)
    {
    }
    // Returns NONE once every row has gone out and the sink accepted the end, whatever
    // happened to the stream on the way.
    IMAGE_ERROR run();

private:
    using BlockDecoder = IMAGE_ERROR (JPEGReducedJob::*)(Comp &, int16_t *, uint64_t *,
                                                         const ScanHeader &);
    // How one kind of scan decodes its blocks and which tables it needs
    struct ScanMode
    {
        BlockDecoder decode;
        bool dcNeeded;
        bool acNeeded;
        bool historyNeeded;
    };

    // Stream
    IMAGE_ERROR allocate_buffers();
    IMAGE_ERROR read_segments();
    IMAGE_ERROR handle_segment(JPEG_MARKER marker, size_t bodyLen, JPEG_MARKER *pending);
    IMAGE_ERROR finish();
    void note_stream_error(IMAGE_ERROR error);
    IMAGE_ERROR read_segment(size_t bodyLen);
    // Segments
    IMAGE_ERROR parse_sof(JPEG_MARKER marker, size_t bodyLen);
    IMAGE_ERROR parse_frame_header(JPEG_MARKER marker, size_t bodyLen);
    IMAGE_ERROR read_frame_components(const FrameComponent *entries);
    void layout_blocks();
    IMAGE_ERROR choose_kept_size();
    IMAGE_ERROR parse_dqt(size_t bodyLen);
    void store_quant_table(int tableId, const uint8_t *values);
    void store_wide_quant_table(int tableId, const u16be_t *values);
    IMAGE_ERROR parse_dht(size_t bodyLen);
    IMAGE_ERROR parse_dri(size_t bodyLen);
    // Scans
    IMAGE_ERROR handle_sos(size_t bodyLen, JPEG_MARKER *pending);
    IMAGE_ERROR read_scan_header(size_t bodyLen, ScanHeader *scan);
    IMAGE_ERROR parse_scan_header(size_t bodyLen, ScanHeader *scan);
    IMAGE_ERROR bind_scan_component(const ScanComponent &entry, ScanHeader *scan, int scanIdx);
    IMAGE_ERROR check_progressive_scan(const ScanHeader &scan) const;
    bool is_scan_redundant(const ScanHeader &scan) const;
    IMAGE_ERROR first_scan_setup(const ScanHeader &scan);
    IMAGE_ERROR decode_scan(const ScanHeader &scan);
    ScanMode select_scan_mode(const ScanHeader &scan) const;
    IMAGE_ERROR latch_quantizers_and_check_tables(const ScanHeader &scan,
                                                  const ScanMode &mode);
    void latch_quantizer(Comp &cmp);
    void allocate_history(const ScanHeader &scan);
    void reset_predictors();
    IMAGE_ERROR decode_mcu_row(const ScanHeader &scan, int mcusX, int mcuLine);
    IMAGE_ERROR decode_mcu(const ScanHeader &scan, int mcuCol, int mcuLine);
    IMAGE_ERROR decode_block_at(Comp &cmp, int blockX, int blockY, const ScanHeader &scan);
    IMAGE_ERROR damage_status() const;
    IMAGE_ERROR output_rest_gray(int firstLine);
    IMAGE_ERROR restart();
    void clear_mcu_row(int mcuLine);
    JPEG_MARKER finish_scan();
    // Blocks
    IMAGE_ERROR read_dc_prediction(Comp &cmp);
    IMAGE_ERROR decode_sequential(Comp &cmp, int16_t *block, uint64_t *history,
                                  const ScanHeader &scan);
    IMAGE_ERROR decode_sequential_ac(Comp &cmp, int16_t *block);
    IMAGE_ERROR decode_dc_first(Comp &cmp, int16_t *block, uint64_t *history,
                                const ScanHeader &scan);
    IMAGE_ERROR decode_dc_refine(Comp &cmp, int16_t *block, uint64_t *history,
                                 const ScanHeader &scan);
    IMAGE_ERROR decode_ac_first(Comp &cmp, int16_t *block, uint64_t *history,
                                const ScanHeader &scan);
    IMAGE_ERROR decode_ac_refine(Comp &cmp, int16_t *block, uint64_t *history,
                                 const ScanHeader &scan);
    IMAGE_ERROR refine_band(Comp &cmp, int16_t *block, uint64_t *history,
                            const ScanHeader &scan, int *zigPtr);
    int refine_past_zeros(int16_t *block, const uint64_t *history, int zig, int zeroRun,
                          int specEnd, int plusOne);
    void refine_coef(int16_t *block, int zig, int plusOne);
    void set_new_coef(int16_t *block, uint64_t *history, int zig, int newVal);
    bool is_coef_nonzero(const int16_t *block, const uint64_t *history, int zig) const;
    // Output
    IMAGE_ERROR emit_mcu_row(int mcuRow);
    IMAGE_ERROR build_mcu_samples(int mcuRow);
    void fill_rgb_row(int rowInMcu);
    void fill_gray_row(int rowInMcu);
    void fill_color_row(int rowInMcu);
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
    const HuffmanTable &dc_table(const Comp &cmp) const { return _huffTables[cmp.dcTbl]; }
    const HuffmanTable &ac_table(const Comp &cmp) const
    { return _huffTables[kACTableBase + cmp.acTbl]; }
    void set_kept_size(int newSize);
    size_t coef_budget(int newSize) const;

    ImageReader &_reader;
    BitReader _bitReader;
    RowSink &_sink;
    ImageBuffer<HuffmanTable> _huffTables;
    ImageBuffer<uint16_t> _quantTables; // kQuantTableCount x 64, natural order
    bool _quantValid[kQuantTableCount] = {};
    ImageBuffer<uint8_t> _segment; // kSegmentBytes
    BlockDecoder _decodeBlock = nullptr;
    int _restartInterval = 0;
    int _eobRun = 0;
    bool _haveFrame = false;
    bool _progressive = false;
    bool _started = false;
    bool _streaming = false;
    bool _outputDone = false;
    // TRUNCATED once the stream ended early, else CORRUPT once it was damaged
    IMAGE_ERROR _streamStatus = IMAGE_ERROR::NONE;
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

void JPEGReducedJob::note_stream_error(IMAGE_ERROR error)
{
    if (_streamStatus != IMAGE_ERROR::TRUNCATED)
        _streamStatus = error;
}

// A body that does not fit is skipped. TRUNCATED if the stream ends inside it.
IMAGE_ERROR JPEGReducedJob::read_segment(size_t bodyLen)
{
    if (bodyLen > kSegmentBytes)
    {
        _reader.skip(bodyLen);
        return IMAGE_ERROR::CORRUPT;
    }
    if (_reader.readn(_segment.get(), bodyLen) != bodyLen)
        return IMAGE_ERROR::TRUNCATED;
    return IMAGE_ERROR::NONE;
}

IMAGE_ERROR JPEGReducedJob::parse_sof(JPEG_MARKER marker, size_t bodyLen)
{
    if (_haveFrame)
        return IMAGE_ERROR::CORRUPT;
    if (is_unsupported_sof(marker))
        return IMAGE_ERROR::UNSUPPORTED;
    if (bodyLen < sizeof(FrameHeader) || bodyLen > kSegmentBytes)
        return IMAGE_ERROR::CORRUPT;
    IMAGE_ERROR err = read_segment(bodyLen);
    if (err != IMAGE_ERROR::NONE)
        return err;
    err = parse_frame_header(marker, bodyLen);
    if (err != IMAGE_ERROR::NONE)
        return err;
    layout_blocks();
    _haveFrame = true;
    return choose_kept_size();
}

IMAGE_ERROR JPEGReducedJob::parse_frame_header(JPEG_MARKER marker, size_t bodyLen)
{
    const FrameHeader *head = reinterpret_cast<const FrameHeader *>(_segment.get());
    _height = head->height;
    _width = head->width;
    int numComps = head->compCount;
    if (head->precision != 8)
        return IMAGE_ERROR::UNSUPPORTED;
    if (numComps != 1 && numComps != 3)
        return IMAGE_ERROR::UNSUPPORTED;
    if (bodyLen != sizeof(FrameHeader) + numComps * sizeof(FrameComponent) || !_width ||
        !_height)
        return IMAGE_ERROR::CORRUPT;
    _compCount = numComps;
    _progressive = marker == JPEG_MARKER::SOF2;
    return read_frame_components(reinterpret_cast<const FrameComponent *>(head + 1));
}

IMAGE_ERROR JPEGReducedJob::read_frame_components(const FrameComponent *entries)
{
    _maxHorizSamp = 1;
    _maxVertSamp = 1;
    for (int compIdx = 0; compIdx < _compCount; compIdx++)
    {
        Comp &cmp = _comp[compIdx];
        cmp.compId = entries[compIdx].compId;
        cmp.horizSamp = entries[compIdx].sampling >> 4;
        cmp.vertSamp = entries[compIdx].sampling & 15;
        cmp.quantTable = entries[compIdx].quantTable;
        // A single-component MCU is one block whatever the declared factors
        if (_compCount == 1)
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
    for (int compIdx = 0; compIdx < _compCount; compIdx++)
    {
        const Comp &cmp = _comp[compIdx];
        if (_maxHorizSamp % cmp.horizSamp || _maxVertSamp % cmp.vertSamp)
            return IMAGE_ERROR::UNSUPPORTED;
    }
    return IMAGE_ERROR::NONE;
}

void JPEGReducedJob::layout_blocks()
{
    _mcuCols = (_width + 8 * _maxHorizSamp - 1) / (8 * _maxHorizSamp);
    _mcuRows = (_height + 8 * _maxVertSamp - 1) / (8 * _maxVertSamp);
    for (int compIdx = 0; compIdx < _compCount; compIdx++)
    {
        Comp &cmp = _comp[compIdx];
        cmp.paddedBlocksX = _mcuCols * cmp.horizSamp;
        cmp.paddedBlocksY = _mcuRows * cmp.vertSamp;
        cmp.coveredBlocksX =
            (((_width * cmp.horizSamp + _maxHorizSamp - 1) / _maxHorizSamp) + 7) / 8;
        cmp.coveredBlocksY =
            (((_height * cmp.vertSamp + _maxVertSamp - 1) / _maxVertSamp) + 7) / 8;
    }
}

// The smallest k/8 reduction that still covers the sink's destination.
IMAGE_ERROR JPEGReducedJob::choose_kept_size()
{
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

void JPEGReducedJob::store_quant_table(int tableId, const uint8_t *values)
{
    uint16_t *table = _quantTables.get() + tableId * kQuantTableEntries;
    for (int zig = 0; zig < 64; zig++)
        table[kZigzagToNatural[zig]] = values[zig];
    _quantValid[tableId] = true;
}

void JPEGReducedJob::store_wide_quant_table(int tableId, const u16be_t *values)
{
    uint16_t *table = _quantTables.get() + tableId * kQuantTableEntries;
    for (int zig = 0; zig < 64; zig++)
        table[kZigzagToNatural[zig]] = values[zig];
    _quantValid[tableId] = true;
}

IMAGE_ERROR JPEGReducedJob::parse_dqt(size_t bodyLen)
{
    IMAGE_ERROR err = read_segment(bodyLen);
    if (err != IMAGE_ERROR::NONE)
        return err;
    size_t pos = 0;
    while (pos < bodyLen)
    {
        int prop = _segment[pos++];
        bool wide = (prop >> 4) != 0;
        int tableId = prop & 15;
        size_t need = wide ? 128 : 64;
        if (tableId >= kQuantTableCount || pos + need > bodyLen)
            return IMAGE_ERROR::CORRUPT;
        const uint8_t *values = _segment.get() + pos;
        if (wide)
            store_wide_quant_table(tableId, reinterpret_cast<const u16be_t *>(values));
        else
            store_quant_table(tableId, values);
        pos += need;
    }
    return IMAGE_ERROR::NONE;
}

IMAGE_ERROR JPEGReducedJob::parse_dht(size_t bodyLen)
{
    IMAGE_ERROR err = read_segment(bodyLen);
    if (err != IMAGE_ERROR::NONE)
        return err;
    IMAGE_ERROR status = IMAGE_ERROR::NONE;
    size_t pos = 0;
    while (pos + 17 <= bodyLen)
    {
        int prop = _segment[pos];
        int tableClass = prop >> 4;
        int tableId = prop & 15;
        const uint8_t *bits = _segment.get() + pos + 1;
        size_t total = 0;
        for (int idx = 0; idx < 16; idx++)
            total += bits[idx];
        if (tableClass > 1 || tableId > 3 || pos + 17 + total > bodyLen || total > 256)
            return IMAGE_ERROR::CORRUPT;
        if (build_huffman_table(_huffTables[tableClass * kACTableBase + tableId], bits,
                                _segment.get() + pos + 17,
                                static_cast<int>(total)) != IMAGE_ERROR::NONE)
            status = IMAGE_ERROR::CORRUPT;
        pos += 17 + total;
    }
    return status;
}

IMAGE_ERROR JPEGReducedJob::parse_dri(size_t bodyLen)
{
    RestartInterval restartInterval;
    if (bodyLen < sizeof(restartInterval))
    {
        _reader.skip(bodyLen);
        return IMAGE_ERROR::NONE;
    }
    if (_reader.readn(reinterpret_cast<uint8_t *>(&restartInterval),
                      sizeof(restartInterval)) != sizeof(restartInterval))
        return IMAGE_ERROR::TRUNCATED;
    _restartInterval = restartInterval.interval;
    if (bodyLen > sizeof(restartInterval))
        _reader.skip(bodyLen - sizeof(restartInterval));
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
            return IMAGE_ERROR::TOO_LARGE;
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

// Returns the marker that ended the entropy data (RSTs skipped).
JPEG_MARKER JPEGReducedJob::finish_scan()
{
    _bitReader.reset();
    JPEG_MARKER marker;
    do
    {
        marker = _bitReader.find_marker();
    } while (is_rst(marker));
    return marker;
}

IMAGE_ERROR JPEGReducedJob::restart()
{
    _bitReader.reset();
    JPEG_MARKER marker = _bitReader.find_marker();
    if (is_rst(marker))
    {
        reset_predictors();
        return IMAGE_ERROR::NONE;
    }
    // A premature marker is left for the segment loop
    if (marker != JPEG_MARKER::END_OF_STREAM)
        _bitReader.marker = marker;
    return IMAGE_ERROR::CORRUPT;
}

void JPEGReducedJob::reset_predictors()
{
    _eobRun = 0;
    for (auto &cmp : _comp)
        cmp.pred = 0;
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

IMAGE_ERROR JPEGReducedJob::read_dc_prediction(Comp &cmp)
{
    int symbol = _bitReader.decode(dc_table(cmp));
    if (symbol < 0 || symbol > 16)
        return IMAGE_ERROR::CORRUPT;
    int diff = symbol ? extend(_bitReader.get_bits(symbol), symbol) : 0;
    cmp.pred += diff;
    return IMAGE_ERROR::NONE;
}

IMAGE_ERROR JPEGReducedJob::decode_sequential(Comp &cmp, int16_t *block, uint64_t *,
                                              const ScanHeader &)
{
    IMAGE_ERROR err = read_dc_prediction(cmp);
    if (err != IMAGE_ERROR::NONE)
        return err;
    block[0] = static_cast<int16_t>(cmp.pred);
    return decode_sequential_ac(cmp, block);
}

IMAGE_ERROR JPEGReducedJob::decode_sequential_ac(Comp &cmp, int16_t *block)
{
    for (int zig = 1; zig < 64; zig++)
    {
        int runSize = _bitReader.decode(ac_table(cmp));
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
        int val = extend(_bitReader.get_bits(size), size);
        int idx = _keep[zig];
        if (idx >= 0)
            block[idx] = static_cast<int16_t>(val);
    }
    return IMAGE_ERROR::NONE;
}

IMAGE_ERROR JPEGReducedJob::decode_dc_first(Comp &cmp, int16_t *block, uint64_t *,
                                            const ScanHeader &scan)
{
    IMAGE_ERROR err = read_dc_prediction(cmp);
    if (err != IMAGE_ERROR::NONE)
        return err;
    block[0] = static_cast<int16_t>(cmp.pred * (1 << scan.approxLow));
    return IMAGE_ERROR::NONE;
}

IMAGE_ERROR JPEGReducedJob::decode_dc_refine(Comp &, int16_t *block, uint64_t *,
                                             const ScanHeader &scan)
{
    if (_bitReader.get_bit())
        block[0] = static_cast<int16_t>(block[0] | (1 << scan.approxLow));
    return IMAGE_ERROR::NONE;
}

IMAGE_ERROR JPEGReducedJob::decode_ac_first(Comp &cmp, int16_t *block, uint64_t *history,
                                            const ScanHeader &scan)
{
    if (_eobRun > 0)
    {
        _eobRun--;
        return IMAGE_ERROR::NONE;
    }
    for (int zig = scan.specStart; zig <= scan.specEnd; zig++)
    {
        int runSize = _bitReader.decode(ac_table(cmp));
        if (runSize < 0)
            return IMAGE_ERROR::CORRUPT;
        int run = runSize >> 4;
        int size = runSize & 15;
        if (size)
        {
            zig += run;
            if (zig > 63)
                return IMAGE_ERROR::CORRUPT;
            int val = extend(_bitReader.get_bits(size), size) * (1 << scan.approxLow);
            int idx = _keep[zig];
            if (idx >= 0)
                block[idx] = static_cast<int16_t>(val);
            if (history)
                *history |= 1ull << zig;
        }
        else if (run == 15)
        {
            zig += 15;
        }
        else
        {
            _eobRun = 1 << run;
            if (run)
                _eobRun += _bitReader.get_bits(run);
            _eobRun--;
            break;
        }
    }
    return IMAGE_ERROR::NONE;
}

// Without a history bitmap every coefficient is stored (k == 8), so the block says.
bool JPEGReducedJob::is_coef_nonzero(const int16_t *block, const uint64_t *history,
                                     int zig) const
{
    if (history)
        return ((*history >> zig) & 1) != 0;
    int idx = _keep[zig];
    return idx >= 0 && block[idx] != 0;
}

void JPEGReducedJob::refine_coef(int16_t *block, int zig, int plusOne)
{
    if (!_bitReader.get_bit())
        return;
    int idx = _keep[zig];
    if (idx < 0)
        return;
    int coef = block[idx];
    if ((coef & plusOne) == 0)
        block[idx] = static_cast<int16_t>(coef >= 0 ? coef + plusOne : coef - plusOne);
}

void JPEGReducedJob::set_new_coef(int16_t *block, uint64_t *history, int zig, int newVal)
{
    if (!newVal || zig > 63)
        return;
    int idx = _keep[zig];
    if (idx >= 0)
        block[idx] = static_cast<int16_t>(newVal);
    if (history)
        *history |= 1ull << zig;
}

// Steps over zeroRun zero coefficients, refining the nonzero ones passed on the way.
int JPEGReducedJob::refine_past_zeros(int16_t *block, const uint64_t *history, int zig,
                                      int zeroRun, int specEnd, int plusOne)
{
    do
    {
        if (is_coef_nonzero(block, history, zig))
            refine_coef(block, zig, plusOne);
        else if (--zeroRun < 0)
            break;
        zig++;
    } while (zig <= specEnd);
    return zig;
}

// Runs until the band ends or an end-of-band run starts, leaving *zigPtr at the stop.
IMAGE_ERROR JPEGReducedJob::refine_band(Comp &cmp, int16_t *block, uint64_t *history,
                                        const ScanHeader &scan, int *zigPtr)
{
    const int plusOne = 1 << scan.approxLow;
    int zig = *zigPtr;
    for (; zig <= scan.specEnd; zig++)
    {
        int runSize = _bitReader.decode(ac_table(cmp));
        if (runSize < 0)
            return IMAGE_ERROR::CORRUPT;
        int run = runSize >> 4;
        int size = runSize & 15;
        int newVal = 0;
        if (size)
        {
            if (size != 1)
                return IMAGE_ERROR::CORRUPT;
            newVal = _bitReader.get_bit() ? plusOne : -plusOne;
        }
        else if (run != 15)
        {
            _eobRun = 1 << run;
            if (run)
                _eobRun += _bitReader.get_bits(run);
            break;
        }
        zig = refine_past_zeros(block, history, zig, run, scan.specEnd, plusOne);
        set_new_coef(block, history, zig, newVal);
    }
    *zigPtr = zig;
    return IMAGE_ERROR::NONE;
}

IMAGE_ERROR JPEGReducedJob::decode_ac_refine(Comp &cmp, int16_t *block, uint64_t *history,
                                             const ScanHeader &scan)
{
    int zig = scan.specStart;
    if (_eobRun == 0)
    {
        IMAGE_ERROR err = refine_band(cmp, block, history, scan, &zig);
        if (err != IMAGE_ERROR::NONE)
            return err;
    }
    if (_eobRun > 0)
    {
        const int plusOne = 1 << scan.approxLow;
        for (; zig <= scan.specEnd; zig++)
            if (is_coef_nonzero(block, history, zig))
                refine_coef(block, zig, plusOne);
        _eobRun--;
    }
    return IMAGE_ERROR::NONE;
}

JPEGReducedJob::ScanMode JPEGReducedJob::select_scan_mode(const ScanHeader &scan) const
{
    if (!_progressive)
        return {&JPEGReducedJob::decode_sequential, true, true, false};
    if (scan.specStart == 0)
    {
        if (scan.approxHigh == 0)
            return {&JPEGReducedJob::decode_dc_first, true, false, false};
        return {&JPEGReducedJob::decode_dc_refine, false, false, false};
    }
    if (scan.approxHigh == 0)
        return {&JPEGReducedJob::decode_ac_first, false, true, true};
    return {&JPEGReducedJob::decode_ac_refine, false, true, false};
}

void JPEGReducedJob::latch_quantizer(Comp &cmp)
{
    if (cmp.quantReady)
        return;
    const uint16_t *quantRow = _quantValid[cmp.quantTable]
                                   ? _quantTables.get() + cmp.quantTable * kQuantTableEntries
                                   : nullptr;
    for (int item = 0; item < _keptCount; item++)
        cmp.quantKept[item] =
            quantRow ? quantRow[(item / _keptSize) * 8 + (item % _keptSize)] : 1.0f;
    cmp.quantReady = true;
}

// CORRUPT when a Huffman table the scan needs was never defined.
IMAGE_ERROR JPEGReducedJob::latch_quantizers_and_check_tables(const ScanHeader &scan,
                                                              const ScanMode &mode)
{
    for (int scanIdx = 0; scanIdx < scan.compCount; scanIdx++)
    {
        Comp &cmp = *scan.comps[scanIdx];
        latch_quantizer(cmp);
        if ((mode.dcNeeded && !dc_table(cmp).valid) || (mode.acNeeded && !ac_table(cmp).valid))
            return IMAGE_ERROR::CORRUPT;
    }
    return IMAGE_ERROR::NONE;
}

// History bitmap for later refinement scans
void JPEGReducedJob::allocate_history(const ScanHeader &scan)
{
    if (_keptSize <= 1 || _keptSize >= 8)
        return;
    Comp &cmp = *scan.comps[0];
    if (cmp.historyBits || cmp.historyStatus != IMAGE_ERROR::NONE)
        return;
    cmp.historyBits =
        image_buffer<uint64_t>(static_cast<size_t>(cmp.paddedBlocksX) * cmp.paddedBlocksY);
    if (!cmp.historyBits)
        cmp.historyStatus = IMAGE_ERROR::NO_MEMORY;
}

// TRUNCATED if the data ran out, else CORRUPT.
IMAGE_ERROR JPEGReducedJob::damage_status() const
{ return _bitReader.eof ? IMAGE_ERROR::TRUNCATED : IMAGE_ERROR::CORRUPT; }

IMAGE_ERROR JPEGReducedJob::decode_block_at(Comp &cmp, int blockX, int blockY,
                                            const ScanHeader &scan)
{
    return (this->*_decodeBlock)(cmp, block_ptr(cmp, blockX, blockY),
                                 history_ptr(cmp, blockX, blockY), scan);
}

IMAGE_ERROR JPEGReducedJob::decode_mcu(const ScanHeader &scan, int mcuCol, int mcuLine)
{
    if (scan.compCount == 1)
        return decode_block_at(*scan.comps[0], mcuCol, mcuLine, scan);
    for (int scanIdx = 0; scanIdx < scan.compCount; scanIdx++)
    {
        Comp &cmp = *scan.comps[scanIdx];
        for (int vert = 0; vert < cmp.vertSamp; vert++)
            for (int horiz = 0; horiz < cmp.horizSamp; horiz++)
            {
                IMAGE_ERROR err = decode_block_at(cmp, mcuCol * cmp.horizSamp + horiz,
                                                  mcuLine * cmp.vertSamp + vert, scan);
                if (err != IMAGE_ERROR::NONE)
                    return err;
            }
    }
    return IMAGE_ERROR::NONE;
}

// TRUNCATED or CORRUPT when the row could not be finished.
IMAGE_ERROR JPEGReducedJob::decode_mcu_row(const ScanHeader &scan, int mcusX, int mcuLine)
{
    for (int mcuCol = 0; mcuCol < mcusX; mcuCol++)
    {
        long mcuIndex = static_cast<long>(mcuLine) * mcusX + mcuCol;
        if (_restartInterval && mcuIndex && mcuIndex % _restartInterval == 0 &&
            restart() != IMAGE_ERROR::NONE)
            return damage_status();
        if (decode_mcu(scan, mcuCol, mcuLine) != IMAGE_ERROR::NONE ||
            _bitReader.is_exhausted())
            return damage_status();
    }
    return IMAGE_ERROR::NONE;
}

// Rows decoded so far are valid; the rest stay gray.
IMAGE_ERROR JPEGReducedJob::output_rest_gray(int firstLine)
{
    IMAGE_ERROR err = emit_mcu_row(firstLine);
    if (err != IMAGE_ERROR::NONE)
        return err;
    for (int rest = firstLine + 1; rest < _mcuRows; rest++)
    {
        clear_mcu_row(rest);
        err = emit_mcu_row(rest);
        if (err != IMAGE_ERROR::NONE)
            return err;
    }
    _outputDone = true;
    return IMAGE_ERROR::NONE;
}

IMAGE_ERROR JPEGReducedJob::decode_scan(const ScanHeader &scan)
{
    const ScanMode mode = select_scan_mode(scan);
    IMAGE_ERROR err = latch_quantizers_and_check_tables(scan, mode);
    if (err != IMAGE_ERROR::NONE)
    {
        note_stream_error(err); // this scan's data is skipped
        // Streaming holds one MCU row, so no later scan can fill the picture in
        return _streaming ? output_rest_gray(0) : IMAGE_ERROR::NONE;
    }
    if (mode.historyNeeded)
        allocate_history(scan);
    _decodeBlock = mode.decode;
    _bitReader.reset();
    reset_predictors();
    const bool singleComp = scan.compCount == 1;
    const int mcusX = singleComp ? scan.comps[0]->coveredBlocksX : _mcuCols;
    const int mcusY = singleComp ? scan.comps[0]->coveredBlocksY : _mcuRows;
    for (int mcuLine = 0; mcuLine < mcusY; mcuLine++)
    {
        if (_streaming)
            clear_mcu_row(mcuLine);
        err = decode_mcu_row(scan, mcusX, mcuLine);
        if (err != IMAGE_ERROR::NONE)
        {
            note_stream_error(err);
            return _streaming ? output_rest_gray(mcuLine) : IMAGE_ERROR::NONE;
        }
        if (_streaming)
        {
            err = emit_mcu_row(mcuLine);
            if (err != IMAGE_ERROR::NONE)
                return err;
        }
    }
    if (_streaming)
        _outputDone = true;
    return IMAGE_ERROR::NONE;
}

IMAGE_ERROR JPEGReducedJob::bind_scan_component(const ScanComponent &entry, ScanHeader *scan,
                                                int scanIdx)
{
    Comp *cmp = nullptr;
    for (int compIdx = 0; compIdx < _compCount; compIdx++)
        if (_comp[compIdx].compId == entry.compId)
            cmp = &_comp[compIdx];
    if (!cmp)
        return IMAGE_ERROR::CORRUPT;
    for (int prev = 0; prev < scanIdx; prev++)
        if (scan->comps[prev] == cmp)
            return IMAGE_ERROR::CORRUPT;
    cmp->dcTbl = (entry.tableSel >> 4) & 3;
    cmp->acTbl = entry.tableSel & 3;
    scan->comps[scanIdx] = cmp;
    return IMAGE_ERROR::NONE;
}

IMAGE_ERROR JPEGReducedJob::check_progressive_scan(const ScanHeader &scan) const
{
    bool isValid = scan.approxLow <= 13 && scan.specStart <= 63 && scan.specEnd <= 63 &&
                   scan.specEnd >= scan.specStart &&
                   (scan.specStart > 0 ? scan.compCount == 1 : scan.specEnd == 0);
    return isValid ? IMAGE_ERROR::NONE : IMAGE_ERROR::CORRUPT;
}

IMAGE_ERROR JPEGReducedJob::parse_scan_header(size_t bodyLen, ScanHeader *scan)
{
    memset(scan, 0, sizeof(*scan));
    scan->compCount = _segment[0];
    if (scan->compCount < 1 || scan->compCount > _compCount ||
        bodyLen != 1 + scan->compCount * sizeof(ScanComponent) + sizeof(ScanTail))
        return IMAGE_ERROR::CORRUPT;
    const ScanComponent *entries = reinterpret_cast<const ScanComponent *>(_segment.get() + 1);
    for (int scanIdx = 0; scanIdx < scan->compCount; scanIdx++)
    {
        IMAGE_ERROR err = bind_scan_component(entries[scanIdx], scan, scanIdx);
        if (err != IMAGE_ERROR::NONE)
            return err;
    }
    const ScanTail *tail = reinterpret_cast<const ScanTail *>(entries + scan->compCount);
    scan->specStart = tail->specStart;
    scan->specEnd = tail->specEnd;
    scan->approxHigh = tail->approx >> 4;
    scan->approxLow = tail->approx & 15;
    return _progressive ? check_progressive_scan(*scan) : IMAGE_ERROR::NONE;
}

// CORRUPT for a damaged header, whose entropy data is then left to the marker scan.
IMAGE_ERROR JPEGReducedJob::read_scan_header(size_t bodyLen, ScanHeader *scan)
{
    if (bodyLen < kMinScanBytes)
    {
        _reader.skip(bodyLen);
        return IMAGE_ERROR::CORRUPT;
    }
    IMAGE_ERROR err = read_segment(bodyLen);
    if (err != IMAGE_ERROR::NONE)
        return err;
    return parse_scan_header(bodyLen, scan);
}

// Scans that cannot change the kept coefficients are skipped without Huffman decoding.
bool JPEGReducedJob::is_scan_redundant(const ScanHeader &scan) const
{
    if (!_progressive || scan.specStart == 0)
        return false;
    if (_keptSize == 1)
        return true;
    return scan.approxHigh > 0 && _keptSize < 8 && !scan.comps[0]->historyBits;
}

IMAGE_ERROR JPEGReducedJob::handle_sos(size_t bodyLen, JPEG_MARKER *pending)
{
    if (!_haveFrame)
        return IMAGE_ERROR::CORRUPT;
    ScanHeader scan;
    IMAGE_ERROR err = read_scan_header(bodyLen, &scan);
    if (err == IMAGE_ERROR::TRUNCATED)
        return err;
    if (err != IMAGE_ERROR::NONE)
    {
        note_stream_error(err);
        return IMAGE_ERROR::NONE;
    }
    if (_outputDone)
        return IMAGE_ERROR::NONE;
    if (!_started)
    {
        err = first_scan_setup(scan);
        if (err != IMAGE_ERROR::NONE)
            return err;
    }
    if (!is_scan_redundant(scan))
    {
        err = decode_scan(scan);
        if (err != IMAGE_ERROR::NONE)
            return err;
    }
    *pending = finish_scan();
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

// Flat gray stands in for a component that never appeared in a scan.
IMAGE_ERROR JPEGReducedJob::build_mcu_samples(int mcuRow)
{
    const int keptSize = _keptSize;
    for (int compIdx = 0; compIdx < _compCount; compIdx++)
    {
        Comp &cmp = _comp[compIdx];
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
    return IMAGE_ERROR::NONE;
}

void JPEGReducedJob::fill_gray_row(int rowInMcu)
{
    const uint8_t *luma = _comp[0].rowSamples.get() +
                          static_cast<size_t>(rowInMcu) * _comp[0].paddedBlocksX * _keptSize;
    uint8_t *dst = _rgbRow.get();
    for (int posX = 0; posX < _outW; posX++, dst += 3)
    {
        dst[0] = luma[posX];
        dst[1] = luma[posX];
        dst[2] = luma[posX];
    }
}

void JPEGReducedJob::fill_color_row(int rowInMcu)
{
    const uint8_t *rowPtr[3];
    int stepX[3];
    for (int compIdx = 0; compIdx < 3; compIdx++)
    {
        int rowDivisor = _maxVertSamp / _comp[compIdx].vertSamp;
        stepX[compIdx] = _maxHorizSamp / _comp[compIdx].horizSamp;
        rowPtr[compIdx] =
            _comp[compIdx].rowSamples.get() + static_cast<size_t>(rowInMcu / rowDivisor) *
                                                  _comp[compIdx].paddedBlocksX * _keptSize;
    }
    uint8_t *dst = _rgbRow.get();
    for (int posX = 0; posX < _outW; posX++, dst += 3)
        ycbcr_to_rgb(rowPtr[0][posX / stepX[0]], rowPtr[1][posX / stepX[1]],
                     rowPtr[2][posX / stepX[2]], dst);
}

void JPEGReducedJob::fill_rgb_row(int rowInMcu)
{
    if (_compCount == 1)
        fill_gray_row(rowInMcu);
    else
        fill_color_row(rowInMcu);
}

IMAGE_ERROR JPEGReducedJob::emit_mcu_row(int mcuRow)
{
    if (!_rgbRow)
    {
        _rgbRow = image_buffer<uint8_t>(static_cast<size_t>(_outW) * 3);
        if (!_rgbRow)
            return IMAGE_ERROR::NO_MEMORY;
    }
    IMAGE_ERROR err = build_mcu_samples(mcuRow);
    if (err != IMAGE_ERROR::NONE)
        return err;
    int firstRow = mcuRow * _maxVertSamp * _keptSize;
    int endRow = firstRow + _maxVertSamp * _keptSize;
    if (endRow > _outH)
        endRow = _outH;
    for (int posY = firstRow; posY < endRow; posY++)
    {
        fill_rgb_row(posY - firstRow);
        err = _sink.row(posY, _rgbRow.get());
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

IMAGE_ERROR JPEGReducedJob::allocate_buffers()
{
    _huffTables = image_buffer<HuffmanTable>(kHuffmanTableCount);
    _quantTables = image_buffer<uint16_t>(kQuantTableCount * kQuantTableEntries);
    _segment = image_buffer<uint8_t>(kSegmentBytes);
    if (!_huffTables || !_quantTables || !_segment)
        return IMAGE_ERROR::NO_MEMORY;
    return IMAGE_ERROR::NONE;
}

IMAGE_ERROR JPEGReducedJob::handle_segment(JPEG_MARKER marker, size_t bodyLen,
                                           JPEG_MARKER *pending)
{
    if (marker == JPEG_MARKER::SOS)
        return handle_sos(bodyLen, pending);
    if (is_sof(marker))
        return parse_sof(marker, bodyLen);
    IMAGE_ERROR err;
    if (marker == JPEG_MARKER::DQT)
        err = parse_dqt(bodyLen);
    else if (marker == JPEG_MARKER::DHT)
        err = parse_dht(bodyLen);
    else if (marker == JPEG_MARKER::DRI)
        err = parse_dri(bodyLen);
    else
        err = _reader.skip(bodyLen) == bodyLen ? IMAGE_ERROR::NONE : IMAGE_ERROR::TRUNCATED;
    // A damaged table leaves the rest of the stream usable
    if (err != IMAGE_ERROR::CORRUPT)
        return err;
    note_stream_error(err);
    return IMAGE_ERROR::NONE;
}

// Walks the segments until EOI, the end of the stream or the last picture row.
IMAGE_ERROR JPEGReducedJob::read_segments()
{
    JPEG_MARKER pending = JPEG_MARKER::NONE;
    for (;;)
    {
        JPEG_MARKER marker = pending;
        pending = JPEG_MARKER::NONE;
        if (marker == JPEG_MARKER::NONE)
            marker = _bitReader.eof ? JPEG_MARKER::END_OF_STREAM : next_marker(_reader);
        if (marker == JPEG_MARKER::END_OF_STREAM)
        {
            note_stream_error(IMAGE_ERROR::TRUNCATED);
            return IMAGE_ERROR::NONE;
        }
        if (marker == JPEG_MARKER::EOI)
            return IMAGE_ERROR::NONE;
        if (is_standalone(marker))
            continue;
        size_t bodyLen;
        IMAGE_ERROR err = read_segment_length(_reader, &bodyLen);
        if (err == IMAGE_ERROR::CORRUPT)
        {
            note_stream_error(err);
            continue;
        }
        if (err == IMAGE_ERROR::NONE)
            err = handle_segment(marker, bodyLen, &pending);
        if (_outputDone)
            return IMAGE_ERROR::NONE;
        if (err == IMAGE_ERROR::TRUNCATED)
        {
            note_stream_error(err);
            return IMAGE_ERROR::NONE;
        }
        if (err != IMAGE_ERROR::NONE)
            return err;
    }
}

IMAGE_ERROR JPEGReducedJob::finish()
{
    if (!_haveFrame || !_started)
        return _streamStatus != IMAGE_ERROR::NONE ? _streamStatus : IMAGE_ERROR::CORRUPT;
    if (!_outputDone)
    {
        IMAGE_ERROR err = output_all();
        if (err != IMAGE_ERROR::NONE)
            return err;
    }
    return _sink.end();
}

IMAGE_ERROR JPEGReducedJob::run()
{
    IMAGE_ERROR err = allocate_buffers();
    if (err != IMAGE_ERROR::NONE)
        return err;
    uint8_t soi[2];
    if (_reader.readn(soi, 2) != 2 || soi[0] != kJPEGMarkerPrefix ||
        soi[1] != static_cast<uint8_t>(JPEG_MARKER::SOI))
        return IMAGE_ERROR::CORRUPT;
    err = read_segments();
    if (err != IMAGE_ERROR::NONE)
        return err;
    return finish();
}
} // namespace

IMAGE_ERROR JPEGReducedDecoder::decode(ImageReader &reader, RowSink &sink)
{
    JPEGReducedJob job(reader, sink);
    return job.run();
}
