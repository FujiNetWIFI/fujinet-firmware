// lib/image: decoders, resampler and the mono and Atari screen formats. The images in
// image_corpus/ are synthetic, generated for these tests. The golden CRCs assume
// -ffp-contract=off.
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include "ImageConversion.h"
#include "ImageDecoder.h"
#include "ImageReader.h"
#include "ImageLimits.h"
#include "atari/AtariScreenFormats.h"
#include "atari/YAILPacket.h"
#include "MonoFormat.h"

#include <atomic>
#include <cstddef>
#include <cstdio>
#include <string>
#include <vector>

namespace {

constexpr uint8_t kMono = 0;
constexpr uint8_t kGR8 = static_cast<uint8_t>(ATARI_IMAGE_FORMAT::GR8);
constexpr uint8_t kGR9 = static_cast<uint8_t>(ATARI_IMAGE_FORMAT::GR9);
constexpr uint8_t kGR10 = static_cast<uint8_t>(ATARI_IMAGE_FORMAT::GR10);
constexpr uint8_t kGR15 = static_cast<uint8_t>(ATARI_IMAGE_FORMAT::GR15);
constexpr uint8_t kThumb = static_cast<uint8_t>(ATARI_IMAGE_FORMAT::THUMB);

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
    return make_atari_screen_format(format);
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

// A 1 x 1000 white PNG.
std::vector<uint8_t> thin_png()
{
    return {
        0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, 0x00, 0x00, 0x00, 0x0d, 0x49, 0x48,
        0x44, 0x52, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x03, 0xe8, 0x01, 0x00, 0x00, 0x00,
        0x00, 0x37, 0xcd, 0xa9, 0xf3, 0x00, 0x00, 0x00, 0x18, 0x49, 0x44, 0x41, 0x54, 0x78,
        0xda, 0x63, 0x68, 0x60, 0x18, 0x85, 0xa3, 0x70, 0x14, 0x8e, 0xc2, 0x51, 0x38, 0x0a,
        0x47, 0xe1, 0x10, 0x87, 0x00, 0x9a, 0x3f, 0xf4, 0x10, 0x0c, 0x58, 0x9c, 0x4e, 0x00,
        0x00, 0x00, 0x00, 0x49, 0x45, 0x4e, 0x44, 0xae, 0x42, 0x60, 0x82,
    };
}

struct Golden
{
    const char *file;
    uint8_t format;
    const char *options;
    size_t length;
    uint32_t crc;
};

// One packet per image, mode and option set.
const Golden kGolden[] = {
    {"base_gray_odd_333x197.jpg", kGR8, "", 8807u, 0x07dfaf46u},
    {"base_gray_odd_333x197.jpg", kGR8, "crop", 8807u, 0xccc1ed8bu},
    {"base_gray_odd_333x197.jpg", kGR8, "contrast", 8807u, 0xd3091bdbu},
    {"base_gray_odd_333x197.jpg", kGR8, "crop,contrast", 8807u, 0xf7103af6u},
    {"base_gray_odd_333x197.jpg", kGR9, "", 8807u, 0x196743f0u},
    {"base_gray_odd_333x197.jpg", kGR9, "crop", 8807u, 0x36a2e431u},
    {"base_gray_odd_333x197.jpg", kGR9, "contrast", 8807u, 0x1e05329bu},
    {"base_gray_odd_333x197.jpg", kGR9, "crop,contrast", 8807u, 0xfa37c256u},
    {"base_gray_odd_333x197.jpg", kGR10, "", 8824u, 0x9dfe3a1eu},
    {"base_gray_odd_333x197.jpg", kGR10, "crop", 8824u, 0xf10c6ed6u},
    {"gif_global.gif", kGR8, "", 8807u, 0x008ad108u},
    {"gif_global.gif", kGR8, "crop", 8807u, 0x10f54d40u},
    {"gif_global.gif", kGR8, "contrast", 8807u, 0xac107cc0u},
    {"gif_global.gif", kGR8, "crop,contrast", 8807u, 0xbee29b34u},
    {"gif_global.gif", kGR9, "", 8807u, 0xae7ff837u},
    {"gif_global.gif", kGR9, "crop", 8807u, 0x80b716b4u},
    {"gif_global.gif", kGR9, "contrast", 8807u, 0x84fc908fu},
    {"gif_global.gif", kGR9, "crop,contrast", 8807u, 0xa98b11dau},
    {"gif_global.gif", kGR10, "", 8824u, 0xeea8b751u},
    {"gif_global.gif", kGR10, "crop", 8824u, 0x6442c71cu},
    {"gif_interlaced.gif", kGR8, "", 8807u, 0x008ad108u},
    {"gif_interlaced.gif", kGR8, "crop", 8807u, 0x10f54d40u},
    {"gif_interlaced.gif", kGR8, "contrast", 8807u, 0xac107cc0u},
    {"gif_interlaced.gif", kGR8, "crop,contrast", 8807u, 0xbee29b34u},
    {"gif_interlaced.gif", kGR9, "", 8807u, 0xae7ff837u},
    {"gif_interlaced.gif", kGR9, "crop", 8807u, 0x80b716b4u},
    {"gif_interlaced.gif", kGR9, "contrast", 8807u, 0x84fc908fu},
    {"gif_interlaced.gif", kGR9, "crop,contrast", 8807u, 0xa98b11dau},
    {"gif_interlaced.gif", kGR10, "", 8824u, 0xeea8b751u},
    {"gif_interlaced.gif", kGR10, "crop", 8824u, 0x6442c71cu},
    {"gif_transparent.gif", kGR8, "", 8807u, 0xc6c886a1u},
    {"gif_transparent.gif", kGR8, "crop", 8807u, 0x4361e08cu},
    {"gif_transparent.gif", kGR8, "contrast", 8807u, 0x16bc41dbu},
    {"gif_transparent.gif", kGR8, "crop,contrast", 8807u, 0x474c3530u},
    {"gif_transparent.gif", kGR9, "", 8807u, 0x247ae3ffu},
    {"gif_transparent.gif", kGR9, "crop", 8807u, 0x3418e63bu},
    {"gif_transparent.gif", kGR9, "contrast", 8807u, 0xd5c68877u},
    {"gif_transparent.gif", kGR9, "crop,contrast", 8807u, 0x1dcb7fe1u},
    {"gif_transparent.gif", kGR10, "", 8824u, 0xe6e151e3u},
    {"gif_transparent.gif", kGR10, "crop", 8824u, 0x48609b6cu},
    {"jpeg_odd_333x197.jpg", kGR8, "", 8807u, 0x705e56dfu},
    {"jpeg_odd_333x197.jpg", kGR8, "crop", 8807u, 0x32189ceeu},
    {"jpeg_odd_333x197.jpg", kGR8, "contrast", 8807u, 0x2d20f137u},
    {"jpeg_odd_333x197.jpg", kGR8, "crop,contrast", 8807u, 0x7f42968eu},
    {"jpeg_odd_333x197.jpg", kGR9, "", 8807u, 0x4370c9e7u},
    {"jpeg_odd_333x197.jpg", kGR9, "crop", 8807u, 0xac167afbu},
    {"jpeg_odd_333x197.jpg", kGR9, "contrast", 8807u, 0x16ed0135u},
    {"jpeg_odd_333x197.jpg", kGR9, "crop,contrast", 8807u, 0x71e49ce9u},
    {"jpeg_odd_333x197.jpg", kGR10, "", 8824u, 0x62922487u},
    {"jpeg_odd_333x197.jpg", kGR10, "crop", 8824u, 0x89385eadu},
    {"jpeg_tall_100x900.jpg", kGR8, "", 8807u, 0xb57bbb3fu},
    {"jpeg_tall_100x900.jpg", kGR8, "crop", 8807u, 0x844283a6u},
    {"jpeg_tall_100x900.jpg", kGR8, "contrast", 8807u, 0xe58760beu},
    {"jpeg_tall_100x900.jpg", kGR8, "crop,contrast", 8807u, 0xb5b1e940u},
    {"jpeg_tall_100x900.jpg", kGR9, "", 8807u, 0xd3458fbcu},
    {"jpeg_tall_100x900.jpg", kGR9, "crop", 8807u, 0x01d839ceu},
    {"jpeg_tall_100x900.jpg", kGR9, "contrast", 8807u, 0xaf2ea49au},
    {"jpeg_tall_100x900.jpg", kGR9, "crop,contrast", 8807u, 0x76171f91u},
    {"jpeg_tall_100x900.jpg", kGR10, "", 8824u, 0x713c42deu},
    {"jpeg_tall_100x900.jpg", kGR10, "crop", 8824u, 0x5631c4c4u},
    {"jpeg_tiny_64x48.jpg", kGR8, "", 8807u, 0x9ef04543u},
    {"jpeg_tiny_64x48.jpg", kGR8, "crop", 8807u, 0x098d07e6u},
    {"jpeg_tiny_64x48.jpg", kGR8, "contrast", 8807u, 0xe51717b3u},
    {"jpeg_tiny_64x48.jpg", kGR8, "crop,contrast", 8807u, 0x6fa27a69u},
    {"jpeg_tiny_64x48.jpg", kGR9, "", 8807u, 0xbee8a14eu},
    {"jpeg_tiny_64x48.jpg", kGR9, "crop", 8807u, 0x05b48d76u},
    {"jpeg_tiny_64x48.jpg", kGR9, "contrast", 8807u, 0x40848677u},
    {"jpeg_tiny_64x48.jpg", kGR9, "crop,contrast", 8807u, 0x2f3912c3u},
    {"jpeg_tiny_64x48.jpg", kGR10, "", 8824u, 0x1ddf94dcu},
    {"jpeg_tiny_64x48.jpg", kGR10, "crop", 8824u, 0xf831c53du},
    {"png_adam7_pal4.png", kGR8, "", 8807u, 0xd26141fdu},
    {"png_adam7_pal4.png", kGR8, "crop", 8807u, 0xb8be7534u},
    {"png_adam7_pal4.png", kGR8, "contrast", 8807u, 0xb265ef13u},
    {"png_adam7_pal4.png", kGR8, "crop,contrast", 8807u, 0xbb9e390bu},
    {"png_adam7_pal4.png", kGR9, "", 8807u, 0x0133259au},
    {"png_adam7_pal4.png", kGR9, "crop", 8807u, 0x0956fe6au},
    {"png_adam7_pal4.png", kGR9, "contrast", 8807u, 0x4bc96f2du},
    {"png_adam7_pal4.png", kGR9, "crop,contrast", 8807u, 0x812cb53du},
    {"png_adam7_pal4.png", kGR10, "", 8824u, 0x66efae07u},
    {"png_adam7_pal4.png", kGR10, "crop", 8824u, 0x7c619b9cu},
    {"png_gray2.png", kGR8, "", 8807u, 0xb2d8942au},
    {"png_gray2.png", kGR8, "crop", 8807u, 0xcc776583u},
    {"png_gray2.png", kGR8, "contrast", 8807u, 0x286e54f3u},
    {"png_gray2.png", kGR8, "crop,contrast", 8807u, 0x3564751eu},
    {"png_gray2.png", kGR9, "", 8807u, 0xc18e5d6au},
    {"png_gray2.png", kGR9, "crop", 8807u, 0x63f69835u},
    {"png_gray2.png", kGR9, "contrast", 8807u, 0xc551fb8cu},
    {"png_gray2.png", kGR9, "crop,contrast", 8807u, 0x3f135521u},
    {"png_gray2.png", kGR10, "", 8824u, 0x79c371f3u},
    {"png_gray2.png", kGR10, "crop", 8824u, 0x313a332du},
    {"png_pal4_trns.png", kGR8, "", 8807u, 0x0e729e24u},
    {"png_pal4_trns.png", kGR8, "crop", 8807u, 0x46895a40u},
    {"png_pal4_trns.png", kGR8, "contrast", 8807u, 0xc1442268u},
    {"png_pal4_trns.png", kGR8, "crop,contrast", 8807u, 0x74a365c8u},
    {"png_pal4_trns.png", kGR9, "", 8807u, 0x6d8430a8u},
    {"png_pal4_trns.png", kGR9, "crop", 8807u, 0x41034d13u},
    {"png_pal4_trns.png", kGR9, "contrast", 8807u, 0xe065c0ffu},
    {"png_pal4_trns.png", kGR9, "crop,contrast", 8807u, 0xdbcb4a8au},
    {"png_pal4_trns.png", kGR10, "", 8824u, 0x7512ea02u},
    {"png_pal4_trns.png", kGR10, "crop", 8824u, 0x9620b7bfu},
    {"png_tiny_64x48.png", kGR8, "", 8807u, 0xa82a62e8u},
    {"png_tiny_64x48.png", kGR8, "crop", 8807u, 0xf79bea34u},
    {"png_tiny_64x48.png", kGR8, "contrast", 8807u, 0x632acaf2u},
    {"png_tiny_64x48.png", kGR8, "crop,contrast", 8807u, 0xf79c025fu},
    {"png_tiny_64x48.png", kGR9, "", 8807u, 0xa6e56f8au},
    {"png_tiny_64x48.png", kGR9, "crop", 8807u, 0xb3c25fc5u},
    {"png_tiny_64x48.png", kGR9, "contrast", 8807u, 0xa77b6974u},
    {"png_tiny_64x48.png", kGR9, "crop,contrast", 8807u, 0x9dee4f4au},
    {"png_tiny_64x48.png", kGR10, "", 8824u, 0xec4acd84u},
    {"png_tiny_64x48.png", kGR10, "crop", 8824u, 0x7ab58d85u},
    {"prog_tiny_64x48.jpg", kGR8, "", 8807u, 0x1f12b080u},
    {"prog_tiny_64x48.jpg", kGR8, "crop", 8807u, 0xba0dbad0u},
    {"prog_tiny_64x48.jpg", kGR8, "contrast", 8807u, 0x7e0c283cu},
    {"prog_tiny_64x48.jpg", kGR8, "crop,contrast", 8807u, 0xce63d087u},
    {"prog_tiny_64x48.jpg", kGR9, "", 8807u, 0xaa03c731u},
    {"prog_tiny_64x48.jpg", kGR9, "crop", 8807u, 0xf230c79du},
    {"prog_tiny_64x48.jpg", kGR9, "contrast", 8807u, 0x0489fc23u},
    {"prog_tiny_64x48.jpg", kGR9, "crop,contrast", 8807u, 0x405b65e2u},
    {"prog_tiny_64x48.jpg", kGR10, "", 8824u, 0xcceb8f0du},
    {"prog_tiny_64x48.jpg", kGR10, "crop", 8824u, 0x4f04d27bu},
    {"trunc_prog_in_dc.jpg", kGR8, "", 8807u, 0x68dcc79fu},
    {"trunc_prog_in_dc.jpg", kGR8, "crop", 8807u, 0x4cbca7dbu},
    {"trunc_prog_in_dc.jpg", kGR8, "contrast", 8807u, 0x699294d4u},
    {"trunc_prog_in_dc.jpg", kGR8, "crop,contrast", 8807u, 0x93221646u},
    {"trunc_prog_in_dc.jpg", kGR9, "", 8807u, 0x80747233u},
    {"trunc_prog_in_dc.jpg", kGR9, "crop", 8807u, 0xf53c0fbcu},
    {"trunc_prog_in_dc.jpg", kGR9, "contrast", 8807u, 0x6d5787eau},
    {"trunc_prog_in_dc.jpg", kGR9, "crop,contrast", 8807u, 0x7d335c69u},
    {"trunc_prog_in_dc.jpg", kGR10, "", 8824u, 0x8905c535u},
    {"trunc_prog_in_dc.jpg", kGR10, "crop", 8824u, 0x51de76d0u},
};

} // namespace

TEST_CASE("packets match the recorded ones")
{
    for (const Golden &golden : kGolden)
    {
        CAPTURE(golden.file);
        CAPTURE(static_cast<int>(golden.format));
        CAPTURE(golden.options);
        Result result = convert_file(golden.file, golden.format, golden.options);
        REQUIRE(result.error == IMAGE_ERROR::NONE);
        CHECK(result.packet.size() == golden.length);
        CHECK(crc32_of(result.packet.data(), result.packet.size()) == golden.crc);
    }
}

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
    {"base_gray_odd_333x197.jpg", "", 160, 120, 0x909a8486u},
    {"base_gray_odd_333x197.jpg", "crop", 160, 120, 0x740da480u},
    {"base_gray_odd_333x197.jpg", "contrast", 160, 120, 0x611ed124u},
    {"base_gray_odd_333x197.jpg", "size=100x75", 100, 75, 0xcac4d77au},
    {"base_gray_odd_333x197.jpg", "size=33x200", 33, 200, 0x69225f56u},
    {"gif_global.gif", "", 160, 120, 0x324b04a1u},
    {"gif_global.gif", "crop", 160, 120, 0x324b04a1u},
    {"gif_global.gif", "contrast", 160, 120, 0xa34c8b9eu},
    {"gif_global.gif", "size=100x75", 100, 75, 0xb7e7ac1cu},
    {"gif_global.gif", "size=33x200", 33, 200, 0x95085d81u},
    {"gif_interlaced.gif", "", 160, 120, 0x324b04a1u},
    {"gif_interlaced.gif", "crop", 160, 120, 0x324b04a1u},
    {"gif_interlaced.gif", "contrast", 160, 120, 0xa34c8b9eu},
    {"gif_interlaced.gif", "size=100x75", 100, 75, 0xb7e7ac1cu},
    {"gif_interlaced.gif", "size=33x200", 33, 200, 0x95085d81u},
    {"gif_transparent.gif", "", 160, 120, 0x9829b173u},
    {"gif_transparent.gif", "crop", 160, 120, 0x9829b173u},
    {"gif_transparent.gif", "contrast", 160, 120, 0x54fd1818u},
    {"gif_transparent.gif", "size=100x75", 100, 75, 0x69406c64u},
    {"gif_transparent.gif", "size=33x200", 33, 200, 0xaabb1071u},
    {"jpeg_odd_333x197.jpg", "", 160, 120, 0xafd3c87du},
    {"jpeg_odd_333x197.jpg", "crop", 160, 120, 0x63db524fu},
    {"jpeg_odd_333x197.jpg", "contrast", 160, 120, 0xd958d493u},
    {"jpeg_odd_333x197.jpg", "size=100x75", 100, 75, 0x2a15b1aau},
    {"jpeg_odd_333x197.jpg", "size=33x200", 33, 200, 0x93d3e419u},
    {"jpeg_tall_100x900.jpg", "", 160, 120, 0x4ce09802u},
    {"jpeg_tall_100x900.jpg", "crop", 160, 120, 0xd87beddau},
    {"jpeg_tall_100x900.jpg", "contrast", 160, 120, 0xa9883aa1u},
    {"jpeg_tall_100x900.jpg", "size=100x75", 100, 75, 0xcebf8720u},
    {"jpeg_tall_100x900.jpg", "size=33x200", 33, 200, 0x447dbd10u},
    {"jpeg_tiny_64x48.jpg", "", 160, 120, 0x4401073fu},
    {"jpeg_tiny_64x48.jpg", "crop", 160, 120, 0x4401073fu},
    {"jpeg_tiny_64x48.jpg", "contrast", 160, 120, 0x80600202u},
    {"jpeg_tiny_64x48.jpg", "size=100x75", 100, 75, 0x4ff62273u},
    {"jpeg_tiny_64x48.jpg", "size=33x200", 33, 200, 0x93f1134fu},
    {"png_adam7_pal4.png", "", 160, 120, 0x9a28e663u},
    {"png_adam7_pal4.png", "crop", 160, 120, 0x9a28e663u},
    {"png_adam7_pal4.png", "contrast", 160, 120, 0xf49fe7c9u},
    {"png_adam7_pal4.png", "size=100x75", 100, 75, 0xad54a863u},
    {"png_adam7_pal4.png", "size=33x200", 33, 200, 0x47c95d7bu},
    {"png_gray2.png", "", 160, 120, 0x1a847f82u},
    {"png_gray2.png", "crop", 160, 120, 0x1a847f82u},
    {"png_gray2.png", "contrast", 160, 120, 0x33010a8cu},
    {"png_gray2.png", "size=100x75", 100, 75, 0x1e37645eu},
    {"png_gray2.png", "size=33x200", 33, 200, 0x2aaf8535u},
    {"png_pal4_trns.png", "", 160, 120, 0x6d8ce954u},
    {"png_pal4_trns.png", "crop", 160, 120, 0x6d8ce954u},
    {"png_pal4_trns.png", "contrast", 160, 120, 0x20956f62u},
    {"png_pal4_trns.png", "size=100x75", 100, 75, 0xc976be79u},
    {"png_pal4_trns.png", "size=33x200", 33, 200, 0xcc9d70efu},
    {"png_tiny_64x48.png", "", 160, 120, 0xa6470ec8u},
    {"png_tiny_64x48.png", "crop", 160, 120, 0xa6470ec8u},
    {"png_tiny_64x48.png", "contrast", 160, 120, 0x1b75da5cu},
    {"png_tiny_64x48.png", "size=100x75", 100, 75, 0xb79f7685u},
    {"png_tiny_64x48.png", "size=33x200", 33, 200, 0x6ddbc6e8u},
    {"prog_tiny_64x48.jpg", "", 160, 120, 0x778d5895u},
    {"prog_tiny_64x48.jpg", "crop", 160, 120, 0x778d5895u},
    {"prog_tiny_64x48.jpg", "contrast", 160, 120, 0x4b581446u},
    {"prog_tiny_64x48.jpg", "size=100x75", 100, 75, 0x5f661662u},
    {"prog_tiny_64x48.jpg", "size=33x200", 33, 200, 0xdb7c63fau},
    {"trunc_prog_in_dc.jpg", "", 160, 120, 0x80683fa7u},
    {"trunc_prog_in_dc.jpg", "crop", 160, 120, 0x80683fa7u},
    {"trunc_prog_in_dc.jpg", "contrast", 160, 120, 0x583ccbc8u},
    {"trunc_prog_in_dc.jpg", "size=100x75", 100, 75, 0x4df2f8f5u},
    {"trunc_prog_in_dc.jpg", "size=33x200", 33, 200, 0x207f07e3u},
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

    for (uint8_t format : {kGR8, kGR9, kGR10, kGR15, kThumb})
    {
        std::unique_ptr<ScreenFormat> other = make_atari_screen_format(format);
        CHECK(apply_image_options(*other, "size=8x8") != IMAGE_ERROR::NONE);
    }
}

TEST_CASE("bad input gives the matching error")
{
    CHECK(convert_file("bad_unknown.bin", kGR8).error == IMAGE_ERROR::NOT_AN_IMAGE);
    CHECK(convert_file("bad_png_truncated.png", kGR8).error == IMAGE_ERROR::TRUNCATED);
    CHECK(convert_file("bad_gif_truncated.gif", kGR9).error == IMAGE_ERROR::TRUNCATED);
    CHECK(convert_file("bad_jpeg_arith_sof9.jpg", kGR10).error == IMAGE_ERROR::UNSUPPORTED);
    CHECK(convert_bytes({}, kGR8).error == IMAGE_ERROR::NOT_AN_IMAGE);
}

TEST_CASE("a JPEG that ends after every row is still a picture")
{
    Result result = convert_file("trunc_prog_in_dc.jpg", kGR9);
    CHECK(result.error == IMAGE_ERROR::NONE);
    CHECK(result.packet.size() == 8807);
}

// Counts the rows it gets and the bytes in them that are not mid gray.
class GrayCheckSink : public RowSink
{
public:
    IMAGE_ERROR begin(int srcW, int srcH) override
    {
        _rowBytes = static_cast<size_t>(srcW) * 3;
        expectedRows = srcH;
        return IMAGE_ERROR::NONE;
    }
    IMAGE_ERROR row(int, const uint8_t *rgb) override
    {
        rows++;
        for (size_t idx = 0; idx < _rowBytes; idx++)
            if (rgb[idx] != 128)
                otherBytes++;
        return IMAGE_ERROR::NONE;
    }
    int rows = 0;
    int expectedRows = 0;
    int otherBytes = 0;

private:
    size_t _rowBytes = 0;
};

TEST_CASE("a JPEG with no Huffman tables is all gray")
{
    std::vector<uint8_t> bytes = read_corpus("base_gray_odd_333x197.jpg");
    size_t pos = 2;
    while (pos + 4 <= bytes.size() && bytes[pos + 1] != 0xDA)
    {
        size_t segmentBytes = 2 + bytes[pos + 2] * 256 + bytes[pos + 3];
        if (bytes[pos + 1] == 0xC4)
            bytes.erase(bytes.begin() + pos, bytes.begin() + pos + segmentBytes);
        else
            pos += segmentBytes;
    }
    std::unique_ptr<ImageDecoder> decoder = ImageDecoder::forSignature(bytes.data(), 8);
    REQUIRE(decoder != nullptr);
    MemorySource source(bytes);
    ImageReader reader(source);
    GrayCheckSink sink;
    CHECK(decoder->decode(reader, sink) == IMAGE_ERROR::NONE);
    CHECK(sink.rows == 197);
    CHECK(sink.rows == sink.expectedRows);
    CHECK(sink.otherBytes == 0);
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

TEST_CASE("gr15 is four grays at 160 x 220 with contrast always on")
{
    std::vector<uint8_t> bytes = read_corpus("jpeg_odd_333x197.jpg");
    Result plain = convert_bytes(bytes, kGR15);
    REQUIRE(plain.error == IMAGE_ERROR::NONE);
    REQUIRE(plain.packet.size() == 8807);
    const uint8_t header[] = {1, 1, 0, 6, 3, 0x60, 0x22};
    CHECK(memcmp(plain.packet.data(), header, sizeof(header)) == 0);

    Result again = convert_bytes(bytes, kGR15);
    CHECK(again.packet == plain.packet);
    Result withContrast = convert_bytes(bytes, kGR15, "contrast");
    CHECK(withContrast.packet == plain.packet);

    Result cropped = convert_bytes(bytes, kGR15, "crop");
    CHECK(cropped.packet.size() == 8807);
    CHECK(cropped.packet != plain.packet);
}

TEST_CASE("a letterboxed gr10 picture keeps black for the bars")
{
    Result result = convert_file("png_tiny_64x48.png", kGR10);
    REQUIRE(result.error == IMAGE_ERROR::NONE);
    const size_t paletteAt = offsetof(YAILPacket::GR10Header, palette);
    const size_t frameAt = sizeof(YAILPacket::GR10Header);
    CHECK(result.packet[paletteAt] == 0);
    CHECK(result.packet[frameAt] == 0);
}

TEST_CASE("a picture too thin to cover a pixel still gives a gr10 screen")
{
    Result result = convert_bytes(thin_png(), kGR10);
    CHECK(result.error == IMAGE_ERROR::NONE);
}

TEST_CASE("the thumbnail is 45 bytes of sprites and colors")
{
    for (const char *name : {"jpeg_tiny_64x48.jpg", "png_tiny_64x48.png", "gif_global.gif", "jpeg_tall_100x900.jpg"})
    {
        CAPTURE(name);
        Result thumb = convert_file(name, kThumb);
        REQUIRE(thumb.error == IMAGE_ERROR::NONE);
        REQUIRE(thumb.packet.size() == 45);
        for (int row = 0; row < 40; row++)
            CHECK((thumb.packet[row] & 0x07) == 0); // 5 pixels wide, in the top bits
        CHECK(convert_file(name, kThumb).packet == thumb.packet);
    }
}

TEST_CASE("the thumbnail background color is left out of the sprites")
{
    std::vector<uint8_t> bytes = read_corpus("png_tiny_64x48.png");
    for (const char *options : {"", "bg=148"})
    {
        CAPTURE(options);
        Result thumb = convert_bytes(bytes, kThumb, options);
        REQUIRE(thumb.error == IMAGE_ERROR::NONE);
        const uint8_t background = options[0] ? 148 : 0;
        for (int sprite = 0; sprite < 5; sprite++)
        {
            bool drawn = false;
            for (int row = 0; row < 8; row++)
                drawn |= thumb.packet[sprite * 8 + row] != 0;
            if (drawn)
                CHECK(thumb.packet[40 + sprite] != background);
        }
    }
}

TEST_CASE("options")
{
    std::unique_ptr<ScreenFormat> thumb = make_atari_screen_format(kThumb);
    std::unique_ptr<ScreenFormat> gray = make_atari_screen_format(kGR9);
    std::unique_ptr<ScreenFormat> gr10 = make_atari_screen_format(kGR10);

    CHECK(apply_image_options(*gray, "") == IMAGE_ERROR::NONE);
    CHECK(apply_image_options(*gray, "crop,contrast") == IMAGE_ERROR::NONE);
    CHECK(gray->crop());
    CHECK(apply_image_options(*gray, " crop ") == IMAGE_ERROR::NONE);
    CHECK(apply_image_options(*gray, ",, contrast ,") == IMAGE_ERROR::NONE);
    CHECK(apply_image_options(*thumb, "bg=148") == IMAGE_ERROR::NONE);
    CHECK(apply_image_options(*thumb, "bg=255") == IMAGE_ERROR::NONE);
    CHECK(apply_image_options(*thumb, "bg=256") != IMAGE_ERROR::NONE);
    CHECK(apply_image_options(*thumb, "bg=") != IMAGE_ERROR::NONE);
    CHECK(apply_image_options(*thumb, "bg=1x") != IMAGE_ERROR::NONE);
    CHECK(apply_image_options(*thumb, "crop") != IMAGE_ERROR::NONE);
    CHECK(apply_image_options(*gray, "bg=148") != IMAGE_ERROR::NONE);
    CHECK(apply_image_options(*gray, "bogus") != IMAGE_ERROR::NONE);
    CHECK(apply_image_options(*gray, "crop=1") != IMAGE_ERROR::NONE);
    CHECK(apply_image_options(*gr10, "crop") == IMAGE_ERROR::NONE);
    CHECK(apply_image_options(*gr10, "contrast") != IMAGE_ERROR::NONE);
}

TEST_CASE("the format byte picks a format")
{
    CHECK(make_atari_screen_format(kGR8)->geometry().physW == 320);
    CHECK(make_atari_screen_format(kGR9)->geometry().physW == 80);
    CHECK(make_atari_screen_format(kGR10)->canvasKind() == CANVAS_KIND::RGB);
    CHECK(make_atari_screen_format(kGR15)->geometry().physW == 160);
    CHECK(make_atari_screen_format(kGR8)->canvasKind() == CANVAS_KIND::GRAY);
    CHECK(make_atari_screen_format(kThumb)->geometry().stretch);
    CHECK(make_atari_screen_format(0) == nullptr);
    CHECK(make_atari_screen_format(1) == nullptr);
    CHECK(make_atari_screen_format(255) == nullptr);
    CHECK(make_format(kMono)->geometry().physW == 160);
    CHECK(make_format(kMono)->canvasKind() == CANVAS_KIND::GRAY);
}

TEST_CASE("cancelling stops the job")
{
    std::vector<uint8_t> bytes = read_corpus("jpeg_odd_333x197.jpg");
    for (size_t limit : {size_t(1), size_t(50), size_t(5000)})
    {
        CAPTURE(limit);
        std::atomic<bool> cancel{false};
        CancellingSource source(bytes, limit, cancel);
        ImageConversion job(source, make_atari_screen_format(kGR9));
        CHECK(job.run(cancel) == IMAGE_ERROR::CANCELLED);
    }
    std::vector<uint8_t> prog = read_corpus("prog_tiny_64x48.jpg");
    std::atomic<bool> cancel{false};
    CancellingSource source(prog, 700, cancel);
    ImageConversion job(source, make_atari_screen_format(kGR10));
    CHECK(job.run(cancel) == IMAGE_ERROR::CANCELLED);
}

TEST_CASE("a download over the cap is too large")
{
    EndlessSource source({0xFF, 0xD8, 0xFF, 0x00});
    ImageConversion job(source, make_atari_screen_format(kGR8));
    CHECK(job.run(g_neverCancel) == IMAGE_ERROR::TOO_LARGE);
}

TEST_CASE("the reader stops at the cap and says so")
{
    EndlessSource source({});
    ImageReader reader(source);
    REQUIRE(reader.status() == IMAGE_ERROR::NONE);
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
