#include "JPEGDecoder.h"

#include "ImageLimits.h"
#include "ImageMemory.h"
#include "JPEGHeader.h"
#include "JPEGReducedDecoder.h"
#include "image_rom.h"

#include <cstring>

namespace
{
// Serves SOI and the saved header segments, then the live reader.
class JPEGReplaySource : public ImageSource
{
public:
    JPEGReplaySource(const JPEGHeader &header, ImageReader &reader) : _header(header), _reader(reader) {}

    size_t read(uint8_t *buf, size_t max) override
    {
        static const uint8_t soi[2] = {0xFF, 0xD8};
        size_t total = _header.size() + sizeof(soi);
        if (_pos < total)
        {
            size_t count = total - _pos < max ? total - _pos : max;
            for (size_t idx = 0; idx < count; idx++)
            {
                size_t offset = _pos + idx;
                buf[idx] = offset < sizeof(soi) ? soi[offset] : _header.data()[offset - sizeof(soi)];
            }
            _pos += count;
            return count;
        }
        size_t avail;
        const uint8_t *win = _reader.window(&avail);
        if (avail > max)
            avail = max;
        memcpy(buf, win, avail);
        _reader.consume(avail);
        return avail;
    }

private:
    const JPEGHeader &_header;
    ImageReader &_reader;
    size_t _pos = 0;
};

struct TJpgContext
{
    ImageSource *source;
    RowSink *sink;
    IMAGE_ERROR error;
    uint8_t *band; // one MCU band: bandW x bandMaxRows x 3
    int bandW;
    int bandTop; // y of the first band row, -1 = none
    int bandRows;
};

UINT tjpg_input(JDEC *jdec, BYTE *buf, UINT len)
{
    TJpgContext *ctx = static_cast<TJpgContext *>(jdec->device);
    UINT done = 0;
    if (!buf)
    {
        uint8_t scratch[128];
        while (done < len)
        {
            size_t want = len - done < sizeof(scratch) ? len - done : sizeof(scratch);
            size_t got = ctx->source->read(scratch, want);
            if (!got)
                break;
            done += static_cast<UINT>(got);
        }
        return done;
    }
    while (done < len)
    {
        size_t got = ctx->source->read(buf + done, len - done);
        if (!got)
            break;
        done += static_cast<UINT>(got);
    }
    return done;
}

IMAGE_ERROR flush_band(TJpgContext *ctx)
{
    if (ctx->bandTop < 0)
        return IMAGE_ERROR::NONE;
    for (int row = 0; row < ctx->bandRows; row++)
    {
        IMAGE_ERROR error =
            ctx->sink->row(ctx->bandTop + row, ctx->band + static_cast<size_t>(row) * ctx->bandW * 3);
        if (error != IMAGE_ERROR::NONE)
            return error;
    }
    ctx->bandTop = -1;
    ctx->bandRows = 0;
    return IMAGE_ERROR::NONE;
}

// TJpgDec delivers MCU rectangles left to right, top to bottom, as RGB888.
UINT tjpg_output(JDEC *jdec, void *bitmap, JRECT *rect)
{
    TJpgContext *ctx = static_cast<TJpgContext *>(jdec->device);
    if (rect->top != ctx->bandTop)
    {
        ctx->error = flush_band(ctx);
        if (ctx->error != IMAGE_ERROR::NONE)
            return 0;
        ctx->bandTop = rect->top;
    }
    int width = rect->right - rect->left + 1;
    int rows = rect->bottom - rect->top + 1;
    if (rect->right >= ctx->bandW)
    {
        ctx->error = IMAGE_ERROR::CORRUPT;
        return 0;
    }
    if (rows > ctx->bandRows)
        ctx->bandRows = rows;
    const uint8_t *pixels = static_cast<const uint8_t *>(bitmap);
    for (int row = 0; row < rows; row++)
    {
        memcpy(ctx->band + (static_cast<size_t>(row) * ctx->bandW + rect->left) * 3, pixels + row * width * 3,
               static_cast<size_t>(width) * 3);
    }
    return 1;
}

IMAGE_ERROR decode_rom(ImageSource &source, RowSink &sink)
{
    TJpgContext ctx = {&source, &sink, IMAGE_ERROR::NONE, nullptr, 0, -1, 0};
    JDEC jdec = {};
    ImageBuffer<uint8_t> pool = image_buffer<uint8_t>(kJPEGPoolBytes);
    if (!pool)
        return IMAGE_ERROR::NO_MEMORY;

    JRESULT status = jd_prepare(&jdec, tjpg_input, pool.get(), kJPEGPoolBytes, &ctx);
    if (status != JDR_OK)
    {
        if (status == JDR_FMT3 || status == JDR_FMT2)
            return IMAGE_ERROR::UNSUPPORTED;
        return status == JDR_MEM1 ? IMAGE_ERROR::NO_MEMORY : IMAGE_ERROR::CORRUPT;
    }

    int origW = jdec.width, origH = jdec.height;
    int dstW, dstH;
    IMAGE_ERROR error = sink.plan(origW, origH, &dstW, &dstH);
    if (error != IMAGE_ERROR::NONE)
        return error;
    // largest descale that leaves the image at least as big as the destination rect
    int scale = 0;
    for (int cand = 3; cand >= 1; cand--)
    {
        int scaledW = origW >> cand, scaledH = origH >> cand;
        if (scaledW >= 1 && scaledH >= 1 && scaledW >= dstW && scaledH >= dstH)
        {
            scale = cand;
            break;
        }
    }
    int scaledW = origW >> scale, scaledH = origH >> scale;
    if (scaledW < 1 || scaledH < 1)
        return IMAGE_ERROR::CORRUPT;
    int bandMax = (jdec.msy * 8) >> scale;
    if (bandMax < 1)
        bandMax = 1;
    ctx.bandW = scaledW;
    ImageBuffer<uint8_t> band = image_buffer<uint8_t>(static_cast<size_t>(scaledW) * bandMax * 3);
    if (!band)
        return IMAGE_ERROR::NO_MEMORY;
    ctx.band = band.get();
    error = sink.begin(scaledW, scaledH);
    if (error != IMAGE_ERROR::NONE)
        return error;
    status = jd_decomp(&jdec, tjpg_output, static_cast<BYTE>(scale));
    if (ctx.error != IMAGE_ERROR::NONE)
        return ctx.error;
    if (status != JDR_OK)
        return status == JDR_INP ? IMAGE_ERROR::TRUNCATED : IMAGE_ERROR::CORRUPT;
    error = flush_band(&ctx);
    if (error != IMAGE_ERROR::NONE)
        return error;
    return sink.end();
}
} // namespace

IMAGE_ERROR JPEGDecoder::decode(ImageReader &reader, RowSink &sink)
{
    JPEGHeader header;
    IMAGE_ERROR error = header.read(reader);
    if (error != IMAGE_ERROR::NONE)
        return error;

    JPEGReplaySource replay(header, reader);
    if (header.romAccepts())
        return decode_rom(replay, sink);

    ImageReader replayReader(replay);
    if (replayReader.status() != IMAGE_ERROR::NONE)
        return replayReader.status();
    JPEGReducedDecoder reduced;
    error = reduced.decode(replayReader, sink);
    _rowsComplete = reduced.rowsComplete();
    return error;
}
