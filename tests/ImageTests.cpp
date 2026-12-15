// lib/image: decoders, resampler and the mono format. The images in image_corpus/ are
// synthetic, generated for these tests. The golden CRCs were recorded from the host converter
// these decoders were ported from, built with -ffp-contract=off.
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include "ImageConversion.h"
#include "ImageDecoder.h"
#include "ImageReader.h"
#include "ImageLimits.h"
#include "MonoFormat.h"

#include <atomic>
#include <cstdio>
#include <string>
#include <vector>

namespace {

constexpr uint8_t kMono = 0;
std::vector<uint8_t> read_corpus(const char *name)
{
    std::string path = std::string(IMAGE_CORPUS_DIR) + "/" + name;
    std::vector<uint8_t> bytes;
    FILE *file = fopen(path.c_str(), "rb");
    REQUIRE_MESSAGE(file != nullptr, path);
    uint8_t chunk[4096];
    size_t got;
    while ((got = fread(chunk, 1, sizeof(chunk), file)) > 0)
        bytes.insert(bytes.end(), chunk, chunk + got);
    fclose(file);
    return bytes;
}

uint32_t crc32_of(const uint8_t *data, size_t size)
{
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t idx = 0; idx < size; idx++)
    {
        crc ^= data[idx];
        for (int bit = 0; bit < 8; bit++)
            crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
    }
    return ~crc;
}

// Delivers a buffer in network-sized pieces, like an HTTP body.
class MemorySource : public ImageSource
{
public:
    explicit MemorySource(const std::vector<uint8_t> &bytes) : _bytes(bytes) {}
    size_t read(uint8_t *buf, size_t max) override
    {
        size_t count = _bytes.size() - _pos;
        if (count > max)
            count = max;
        if (count > 1000)
            count = 1000;
        memcpy(buf, _bytes.data() + _pos, count);
        _pos += count;
        return count;
    }

private:
    const std::vector<uint8_t> &_bytes;
    size_t _pos = 0;
};

// Sets the cancel flag once it has delivered limit bytes.
class CancellingSource : public ImageSource
{
public:
    CancellingSource(const std::vector<uint8_t> &bytes, size_t limit, std::atomic<bool> &cancel)
        : _inner(bytes), _limit(limit), _cancel(cancel)
    {
    }
    size_t read(uint8_t *buf, size_t max) override
    {
        size_t count = _inner.read(buf, max);
        _delivered += count;
        if (_delivered >= _limit)
            _cancel = true;
        return count;
    }

private:
    MemorySource _inner;
    size_t _limit;
    size_t _delivered = 0;
    std::atomic<bool> &_cancel;
};

// A stream that never ends: a few bytes of header, then zeros.
class EndlessSource : public ImageSource
{
public:
    explicit EndlessSource(std::vector<uint8_t> head) : _head(std::move(head)) {}
    size_t read(uint8_t *buf, size_t max) override
    {
        size_t count = max < 1460 ? max : 1460;
        for (size_t idx = 0; idx < count; idx++)
            buf[idx] = _pos + idx < _head.size() ? _head[_pos + idx] : 0;
        _pos += count;
        return count;
    }

private:
    std::vector<uint8_t> _head;
    size_t _pos = 0;
};

std::atomic<bool> g_neverCancel{false};

std::unique_ptr<ScreenFormat> make_format(uint8_t format)
{
    if (format == kMono)
        return std::make_unique<MonoFormat>();
    return nullptr;
}

struct Result
{
    IMAGE_ERROR error = IMAGE_ERROR::NONE;
    std::vector<uint8_t> packet;
};

Result convert_bytes(const std::vector<uint8_t> &bytes, uint8_t format, const char *options = "")
{
    Result result;
    std::unique_ptr<ScreenFormat> screen = make_format(format);
    REQUIRE(screen != nullptr);
    result.error = apply_image_options(*screen, options);
    if (result.error != IMAGE_ERROR::NONE)
        return result;
    MemorySource source(bytes);
    ImageConversion job(source, std::move(screen));
    result.error = job.run(g_neverCancel);
    if (result.error == IMAGE_ERROR::NONE)
        result.packet.assign(job.data(), job.data() + job.size());
    return result;
}

Result convert_file(const char *name, uint8_t format, const char *options = "")
{
    return convert_bytes(read_corpus(name), format, options);
}

} // namespace

struct MonoGolden
{
    const char *file;
    const char *options;
    int width;
    int height;
    uint32_t crc;
};

// Mono packets: ((width + 7) / 8) * height bytes, whatever the image.
const MonoGolden kMonoGolden[] = {
    {"gif_global.gif", "", 160, 120, 0x3b974ad7u},
    {"gif_global.gif", "crop", 160, 120, 0x3b974ad7u},
    {"gif_global.gif", "contrast", 160, 120, 0x87a7cd14u},
    {"gif_global.gif", "size=100x75", 100, 75, 0x94e75487u},
    {"gif_global.gif", "size=33x200", 33, 200, 0xec0f53c8u},
    {"gif_interlaced.gif", "", 160, 120, 0x3b974ad7u},
    {"gif_interlaced.gif", "crop", 160, 120, 0x3b974ad7u},
    {"gif_interlaced.gif", "contrast", 160, 120, 0x87a7cd14u},
    {"gif_interlaced.gif", "size=100x75", 100, 75, 0x94e75487u},
    {"gif_interlaced.gif", "size=33x200", 33, 200, 0xec0f53c8u},
    {"gif_transparent.gif", "", 160, 120, 0xdd230e47u},
    {"gif_transparent.gif", "crop", 160, 120, 0xdd230e47u},
    {"gif_transparent.gif", "contrast", 160, 120, 0xd29c1a00u},
    {"gif_transparent.gif", "size=100x75", 100, 75, 0xaa1fa270u},
    {"gif_transparent.gif", "size=33x200", 33, 200, 0xb67dd514u},
    {"jpeg_odd_333x197.jpg", "", 160, 120, 0xb43f16e4u},
    {"jpeg_odd_333x197.jpg", "crop", 160, 120, 0x74d6e982u},
    {"jpeg_odd_333x197.jpg", "contrast", 160, 120, 0x596e2fe0u},
    {"jpeg_odd_333x197.jpg", "size=100x75", 100, 75, 0xc170ea10u},
    {"jpeg_odd_333x197.jpg", "size=33x200", 33, 200, 0xf1933873u},
    {"jpeg_tall_100x900.jpg", "", 160, 120, 0xbd21fa00u},
    {"jpeg_tall_100x900.jpg", "crop", 160, 120, 0x6706f59bu},
    {"jpeg_tall_100x900.jpg", "contrast", 160, 120, 0x63292c86u},
    {"jpeg_tall_100x900.jpg", "size=100x75", 100, 75, 0x6763bd2du},
    {"jpeg_tall_100x900.jpg", "size=33x200", 33, 200, 0x06472b10u},
    {"jpeg_tiny_64x48.jpg", "", 160, 120, 0x3f1cd668u},
    {"jpeg_tiny_64x48.jpg", "crop", 160, 120, 0x3f1cd668u},
    {"jpeg_tiny_64x48.jpg", "contrast", 160, 120, 0x7367e80fu},
    {"jpeg_tiny_64x48.jpg", "size=100x75", 100, 75, 0x44713db7u},
    {"jpeg_tiny_64x48.jpg", "size=33x200", 33, 200, 0xcc56e5f9u},
    {"png_adam7_pal4.png", "", 160, 120, 0xea5615bfu},
    {"png_adam7_pal4.png", "crop", 160, 120, 0xea5615bfu},
    {"png_adam7_pal4.png", "contrast", 160, 120, 0x476c785bu},
    {"png_adam7_pal4.png", "size=100x75", 100, 75, 0xce557ad8u},
    {"png_adam7_pal4.png", "size=33x200", 33, 200, 0x77dae109u},
    {"png_gray2.png", "", 160, 120, 0x6765c7d9u},
    {"png_gray2.png", "crop", 160, 120, 0x6765c7d9u},
    {"png_gray2.png", "contrast", 160, 120, 0x6d4ccfb1u},
    {"png_gray2.png", "size=100x75", 100, 75, 0x1b008480u},
    {"png_gray2.png", "size=33x200", 33, 200, 0x816a09f4u},
    {"png_pal4_trns.png", "", 160, 120, 0xd6c3e389u},
    {"png_pal4_trns.png", "crop", 160, 120, 0xd6c3e389u},
    {"png_pal4_trns.png", "contrast", 160, 120, 0x258a72cau},
    {"png_pal4_trns.png", "size=100x75", 100, 75, 0x357885fcu},
    {"png_pal4_trns.png", "size=33x200", 33, 200, 0x8fffc045u},
    {"png_tiny_64x48.png", "", 160, 120, 0x0e3defabu},
    {"png_tiny_64x48.png", "crop", 160, 120, 0x0e3defabu},
    {"png_tiny_64x48.png", "contrast", 160, 120, 0x6bf19469u},
    {"png_tiny_64x48.png", "size=100x75", 100, 75, 0xa3e4e0d6u},
    {"png_tiny_64x48.png", "size=33x200", 33, 200, 0x7b121038u},
};

TEST_CASE("mono packets match the recorded ones")
{
    for (const MonoGolden &golden : kMonoGolden)
    {
        CAPTURE(golden.file);
        CAPTURE(golden.options);
        Result result = convert_file(golden.file, kMono, golden.options);
        REQUIRE(result.error == IMAGE_ERROR::NONE);
        const size_t rowBytes = static_cast<size_t>(golden.width + 7) / 8;
        REQUIRE(result.packet.size() == rowBytes * golden.height);
        const unsigned padding = golden.width % 8 == 0 ? 0u : 0xFFu >> (golden.width % 8);
        for (int row = 0; row < golden.height; row++)
            CHECK((result.packet[row * rowBytes + rowBytes - 1] & padding) == 0u);
        CHECK(crc32_of(result.packet.data(), result.packet.size()) == golden.crc);
    }
}

TEST_CASE("mono is 160 x 120 unless sized")
{
    std::vector<uint8_t> bytes = read_corpus("png_tiny_64x48.png");
    CHECK(convert_bytes(bytes, kMono).packet.size() == 2400);
    CHECK(convert_bytes(bytes, kMono, "size=8x8").packet.size() == 8);
    CHECK(convert_bytes(bytes, kMono, "size=9x3").packet.size() == 6);
    CHECK(convert_bytes(bytes, kMono, "size=2048x2048").packet.size() == 256 * 2048);
    CHECK(convert_bytes(bytes, kMono, "contrast,size=16x2,crop").packet.size() == 4);
    CHECK(convert_bytes(bytes, kMono, "size=8x8").packet != convert_bytes(bytes, kMono, "size=8X8,crop").packet);
}

TEST_CASE("mono size option")
{
    for (const char *good : {"size=1x1", "size=2048x2048", "size=5X7", "size=160x120"})
    {
        CAPTURE(good);
        std::unique_ptr<ScreenFormat> mono = make_format(kMono);
        CHECK(apply_image_options(*mono, good) == IMAGE_ERROR::NONE);
    }
    for (const char *bad : {"size=0x5", "size=5x0", "size=2049x1", "size=1x2049", "size=5x", "size=x5",
                            "size=5x7x", "size=", "size", "size=5", "size=+5x7", "size=-5x7", "size=5 x7",
                            "size=0x5x", "size=5y7", "size=1e1x5", "size=99999999999x5", "size=5x7=1"})
    {
        CAPTURE(bad);
        std::unique_ptr<ScreenFormat> mono = make_format(kMono);
        CHECK(apply_image_options(*mono, bad) == IMAGE_ERROR::UNSUPPORTED);
    }
    std::unique_ptr<ScreenFormat> mono = make_format(kMono);
    CHECK(apply_image_options(*mono, "size=33x200") == IMAGE_ERROR::NONE);
    CHECK(mono->geometry().physW == 33);
    CHECK(mono->geometry().physH == 200);
    CHECK(mono->geometry().logW == 33);
    CHECK(mono->geometry().bpp == 1);
    CHECK(apply_image_options(*mono, "bg=1") != IMAGE_ERROR::NONE);
}

TEST_CASE("bad input gives the matching error")
{
    CHECK(convert_file("bad_unknown.bin", kMono).error == IMAGE_ERROR::NOT_AN_IMAGE);
    CHECK(convert_file("bad_png_truncated.png", kMono).error == IMAGE_ERROR::TRUNCATED);
    CHECK(convert_file("bad_gif_truncated.gif", kMono).error == IMAGE_ERROR::TRUNCATED);
    CHECK(convert_file("bad_jpeg_arith_sof9.jpg", kMono).error == IMAGE_ERROR::UNSUPPORTED);
    CHECK(convert_bytes({}, kMono).error == IMAGE_ERROR::NOT_AN_IMAGE);
}

TEST_CASE("the signature picks the decoder")
{
    const uint8_t jpeg[] = {0xFF, 0xD8, 0xFF};
    const uint8_t png[] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
    const uint8_t gif89[] = {'G', 'I', 'F', '8', '9', 'a'};
    const uint8_t gif87[] = {'G', 'I', 'F', '8', '7', 'a'};
    const uint8_t pngShort[] = {0x89, 'P', 'N', 'G'};
    const uint8_t jpegShort[] = {0xFF, 0xD8};
    CHECK(ImageDecoder::forSignature(jpeg, sizeof(jpeg)) != nullptr);
    CHECK(ImageDecoder::forSignature(png, sizeof(png)) != nullptr);
    CHECK(ImageDecoder::forSignature(gif89, sizeof(gif89)) != nullptr);
    CHECK(ImageDecoder::forSignature(gif87, sizeof(gif87)) != nullptr);
    CHECK(ImageDecoder::forSignature(pngShort, sizeof(pngShort)) == nullptr);
    CHECK(ImageDecoder::forSignature(jpegShort, sizeof(jpegShort)) == nullptr);
    CHECK(ImageDecoder::forSignature(nullptr, 0) == nullptr);
}

TEST_CASE("cancelling stops the job")
{
    std::vector<uint8_t> bytes = read_corpus("jpeg_odd_333x197.jpg");
    for (size_t limit : {size_t(1), size_t(50), size_t(5000)})
    {
        CAPTURE(limit);
        std::atomic<bool> cancel{false};
        CancellingSource source(bytes, limit, cancel);
        ImageConversion job(source, make_format(kMono));
        CHECK(job.run(cancel) == IMAGE_ERROR::CANCELLED);
    }
}

TEST_CASE("a download over the cap is too large")
{
    EndlessSource source({0xFF, 0xD8, 0xFF, 0x00});
    ImageConversion job(source, make_format(kMono));
    CHECK(job.run(g_neverCancel) == IMAGE_ERROR::TOO_LARGE);
}

TEST_CASE("the reader stops at the cap and says so")
{
    EndlessSource source({});
    ImageReader reader(source);
    REQUIRE(reader.ok());
    size_t total = 0;
    size_t avail;
    while (reader.window(&avail), avail > 0)
    {
        total += avail;
        reader.consume(avail);
    }
    CHECK(total == kMaxImageBytes);
    CHECK(reader.overLimit());

    std::vector<uint8_t> bytes(100, 7);
    MemorySource finite(bytes);
    ImageReader small(finite);
    uint8_t buf[200];
    CHECK(small.readn(buf, sizeof(buf)) == 100);
    CHECK(!small.overLimit());
}

TEST_CASE("error names")
{
    CHECK(std::string(image_error_name(IMAGE_ERROR::NONE)) == "NONE");
    CHECK(std::string(image_error_name(IMAGE_ERROR::TOO_LARGE)) == "TOO_LARGE");
    CHECK(std::string(image_error_name(IMAGE_ERROR::CANCELLED)) == "CANCELLED");
}
