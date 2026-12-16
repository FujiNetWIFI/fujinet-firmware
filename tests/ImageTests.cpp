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
#include "MonoFormat.h"

#include <atomic>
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
    {"base_gray_odd_333x197.jpg", kGR8, "", 8807u, 0xb5313970u},
    {"base_gray_odd_333x197.jpg", kGR8, "crop", 8807u, 0xc1fd1538u},
    {"base_gray_odd_333x197.jpg", kGR8, "contrast", 8807u, 0x78722a28u},
    {"base_gray_odd_333x197.jpg", kGR8, "crop,contrast", 8807u, 0xeefa8cfbu},
    {"base_gray_odd_333x197.jpg", kGR9, "", 8807u, 0xfdef3b01u},
    {"base_gray_odd_333x197.jpg", kGR9, "crop", 8807u, 0x0c5a0fc4u},
    {"base_gray_odd_333x197.jpg", kGR9, "contrast", 8807u, 0x1e88e3b9u},
    {"base_gray_odd_333x197.jpg", kGR9, "crop,contrast", 8807u, 0x51439d9eu},
    {"base_gray_odd_333x197.jpg", kGR10, "", 8824u, 0x26aa0fbbu},
    {"base_gray_odd_333x197.jpg", kGR10, "crop", 8824u, 0xc23fb838u},
    {"gif_global.gif", kGR8, "", 8807u, 0xf8ca3fb8u},
    {"gif_global.gif", kGR8, "crop", 8807u, 0xab50a6eeu},
    {"gif_global.gif", kGR8, "contrast", 8807u, 0x48ad9d11u},
    {"gif_global.gif", kGR8, "crop,contrast", 8807u, 0x72bcae20u},
    {"gif_global.gif", kGR9, "", 8807u, 0x2c6a68a7u},
    {"gif_global.gif", kGR9, "crop", 8807u, 0x5bd021a0u},
    {"gif_global.gif", kGR9, "contrast", 8807u, 0x407d91f0u},
    {"gif_global.gif", kGR9, "crop,contrast", 8807u, 0x2ed1722cu},
    {"gif_global.gif", kGR10, "", 8824u, 0x245d0da7u},
    {"gif_global.gif", kGR10, "crop", 8824u, 0x061bc1c3u},
    {"gif_interlaced.gif", kGR8, "", 8807u, 0xf8ca3fb8u},
    {"gif_interlaced.gif", kGR8, "crop", 8807u, 0xab50a6eeu},
    {"gif_interlaced.gif", kGR8, "contrast", 8807u, 0x48ad9d11u},
    {"gif_interlaced.gif", kGR8, "crop,contrast", 8807u, 0x72bcae20u},
    {"gif_interlaced.gif", kGR9, "", 8807u, 0x2c6a68a7u},
    {"gif_interlaced.gif", kGR9, "crop", 8807u, 0x5bd021a0u},
    {"gif_interlaced.gif", kGR9, "contrast", 8807u, 0x407d91f0u},
    {"gif_interlaced.gif", kGR9, "crop,contrast", 8807u, 0x2ed1722cu},
    {"gif_interlaced.gif", kGR10, "", 8824u, 0x245d0da7u},
    {"gif_interlaced.gif", kGR10, "crop", 8824u, 0x061bc1c3u},
    {"gif_transparent.gif", kGR8, "", 8807u, 0xde856b4fu},
    {"gif_transparent.gif", kGR8, "crop", 8807u, 0xdcc9e6c2u},
    {"gif_transparent.gif", kGR8, "contrast", 8807u, 0xf0cae01fu},
    {"gif_transparent.gif", kGR8, "crop,contrast", 8807u, 0xe9edbb80u},
    {"gif_transparent.gif", kGR9, "", 8807u, 0x1c5a8046u},
    {"gif_transparent.gif", kGR9, "crop", 8807u, 0x03aedc14u},
    {"gif_transparent.gif", kGR9, "contrast", 8807u, 0x7aaa22f7u},
    {"gif_transparent.gif", kGR9, "crop,contrast", 8807u, 0x77fde863u},
    {"gif_transparent.gif", kGR10, "", 8824u, 0xae94c7ceu},
    {"gif_transparent.gif", kGR10, "crop", 8824u, 0x0e4f1dedu},
    {"jpeg_odd_333x197.jpg", kGR8, "", 8807u, 0x8c4a0199u},
    {"jpeg_odd_333x197.jpg", kGR8, "crop", 8807u, 0x441b7cb0u},
    {"jpeg_odd_333x197.jpg", kGR8, "contrast", 8807u, 0x0c202329u},
    {"jpeg_odd_333x197.jpg", kGR8, "crop,contrast", 8807u, 0xc278de47u},
    {"jpeg_odd_333x197.jpg", kGR9, "", 8807u, 0xb430f097u},
    {"jpeg_odd_333x197.jpg", kGR9, "crop", 8807u, 0xecfb89feu},
    {"jpeg_odd_333x197.jpg", kGR9, "contrast", 8807u, 0x6c167a74u},
    {"jpeg_odd_333x197.jpg", kGR9, "crop,contrast", 8807u, 0x300ceb1cu},
    {"jpeg_odd_333x197.jpg", kGR10, "", 8824u, 0xd8120a1bu},
    {"jpeg_odd_333x197.jpg", kGR10, "crop", 8824u, 0xaa65052cu},
    {"jpeg_tall_100x900.jpg", kGR8, "", 8807u, 0x01f6001du},
    {"jpeg_tall_100x900.jpg", kGR8, "crop", 8807u, 0xe2f0b38eu},
    {"jpeg_tall_100x900.jpg", kGR8, "contrast", 8807u, 0xfc22b113u},
    {"jpeg_tall_100x900.jpg", kGR8, "crop,contrast", 8807u, 0x5fb06321u},
    {"jpeg_tall_100x900.jpg", kGR9, "", 8807u, 0x8fc05620u},
    {"jpeg_tall_100x900.jpg", kGR9, "crop", 8807u, 0x4834705fu},
    {"jpeg_tall_100x900.jpg", kGR9, "contrast", 8807u, 0x6eb66c74u},
    {"jpeg_tall_100x900.jpg", kGR9, "crop,contrast", 8807u, 0x5062bc71u},
    {"jpeg_tall_100x900.jpg", kGR10, "", 8824u, 0x3279fbedu},
    {"jpeg_tall_100x900.jpg", kGR10, "crop", 8824u, 0xc46fa93du},
    {"jpeg_tiny_64x48.jpg", kGR8, "", 8807u, 0xe2e9c539u},
    {"jpeg_tiny_64x48.jpg", kGR8, "crop", 8807u, 0x0a8ea144u},
    {"jpeg_tiny_64x48.jpg", kGR8, "contrast", 8807u, 0x9c8b118du},
    {"jpeg_tiny_64x48.jpg", kGR8, "crop,contrast", 8807u, 0x9724185du},
    {"jpeg_tiny_64x48.jpg", kGR9, "", 8807u, 0x2cd8b79bu},
    {"jpeg_tiny_64x48.jpg", kGR9, "crop", 8807u, 0x7756eae6u},
    {"jpeg_tiny_64x48.jpg", kGR9, "contrast", 8807u, 0x842e450fu},
    {"jpeg_tiny_64x48.jpg", kGR9, "crop,contrast", 8807u, 0x0fbeef0eu},
    {"jpeg_tiny_64x48.jpg", kGR10, "", 8824u, 0x1fa479c5u},
    {"jpeg_tiny_64x48.jpg", kGR10, "crop", 8824u, 0xceec67bdu},
    {"png_adam7_pal4.png", kGR8, "", 8807u, 0xeed42aa4u},
    {"png_adam7_pal4.png", kGR8, "crop", 8807u, 0x68a23b3cu},
    {"png_adam7_pal4.png", kGR8, "contrast", 8807u, 0xd3b4f099u},
    {"png_adam7_pal4.png", kGR8, "crop,contrast", 8807u, 0xdfd91245u},
    {"png_adam7_pal4.png", kGR9, "", 8807u, 0xc7bbcd27u},
    {"png_adam7_pal4.png", kGR9, "crop", 8807u, 0x11287a99u},
    {"png_adam7_pal4.png", kGR9, "contrast", 8807u, 0xb164ee1au},
    {"png_adam7_pal4.png", kGR9, "crop,contrast", 8807u, 0xd6b7dc79u},
    {"png_adam7_pal4.png", kGR10, "", 8824u, 0x14f31724u},
    {"png_adam7_pal4.png", kGR10, "crop", 8824u, 0x355d68c2u},
    {"png_gray2.png", kGR8, "", 8807u, 0xa4d3be6eu},
    {"png_gray2.png", kGR8, "crop", 8807u, 0xc4dde1ecu},
    {"png_gray2.png", kGR8, "contrast", 8807u, 0xea04309fu},
    {"png_gray2.png", kGR8, "crop,contrast", 8807u, 0xbe9742a6u},
    {"png_gray2.png", kGR9, "", 8807u, 0xb46468fdu},
    {"png_gray2.png", kGR9, "crop", 8807u, 0xf8367e47u},
    {"png_gray2.png", kGR9, "contrast", 8807u, 0xc0b3371eu},
    {"png_gray2.png", kGR9, "crop,contrast", 8807u, 0x47b81659u},
    {"png_gray2.png", kGR10, "", 8824u, 0xd35898d9u},
    {"png_gray2.png", kGR10, "crop", 8824u, 0xbdc7640eu},
    {"png_pal4_trns.png", kGR8, "", 8807u, 0x2b36d15fu},
    {"png_pal4_trns.png", kGR8, "crop", 8807u, 0x3a0e4fa0u},
    {"png_pal4_trns.png", kGR8, "contrast", 8807u, 0xdd1a9cf6u},
    {"png_pal4_trns.png", kGR8, "crop,contrast", 8807u, 0x15e0c7b9u},
    {"png_pal4_trns.png", kGR9, "", 8807u, 0x2f02647cu},
    {"png_pal4_trns.png", kGR9, "crop", 8807u, 0x231442c2u},
    {"png_pal4_trns.png", kGR9, "contrast", 8807u, 0xb557d754u},
    {"png_pal4_trns.png", kGR9, "crop,contrast", 8807u, 0xf4036a91u},
    {"png_pal4_trns.png", kGR10, "", 8824u, 0x45f2344au},
    {"png_pal4_trns.png", kGR10, "crop", 8824u, 0xf36ec278u},
    {"png_tiny_64x48.png", kGR8, "", 8807u, 0x8a9d5d5du},
    {"png_tiny_64x48.png", kGR8, "crop", 8807u, 0xb48d7f58u},
    {"png_tiny_64x48.png", kGR8, "contrast", 8807u, 0x4bf9bc55u},
    {"png_tiny_64x48.png", kGR8, "crop,contrast", 8807u, 0xf6b76a35u},
    {"png_tiny_64x48.png", kGR9, "", 8807u, 0x6e1562deu},
    {"png_tiny_64x48.png", kGR9, "crop", 8807u, 0xa5de581eu},
    {"png_tiny_64x48.png", kGR9, "contrast", 8807u, 0x667a6549u},
    {"png_tiny_64x48.png", kGR9, "crop,contrast", 8807u, 0x0e1ae022u},
    {"png_tiny_64x48.png", kGR10, "", 8824u, 0x90b3deeau},
    {"png_tiny_64x48.png", kGR10, "crop", 8824u, 0xe965031bu},
    {"prog_tiny_64x48.jpg", kGR8, "", 8807u, 0x82adc551u},
    {"prog_tiny_64x48.jpg", kGR8, "crop", 8807u, 0x22b217e1u},
    {"prog_tiny_64x48.jpg", kGR8, "contrast", 8807u, 0x1e794dffu},
    {"prog_tiny_64x48.jpg", kGR8, "crop,contrast", 8807u, 0x22b9f730u},
    {"prog_tiny_64x48.jpg", kGR9, "", 8807u, 0xc53679c8u},
    {"prog_tiny_64x48.jpg", kGR9, "crop", 8807u, 0x582cfa9fu},
    {"prog_tiny_64x48.jpg", kGR9, "contrast", 8807u, 0x6a0adf29u},
    {"prog_tiny_64x48.jpg", kGR9, "crop,contrast", 8807u, 0x45d784ebu},
    {"prog_tiny_64x48.jpg", kGR10, "", 8824u, 0x9d282ba4u},
    {"prog_tiny_64x48.jpg", kGR10, "crop", 8824u, 0x60eda22bu},
    {"trunc_prog_in_dc.jpg", kGR8, "", 8807u, 0x09c829f5u},
    {"trunc_prog_in_dc.jpg", kGR8, "crop", 8807u, 0x295ded41u},
    {"trunc_prog_in_dc.jpg", kGR8, "contrast", 8807u, 0x976f8c8du},
    {"trunc_prog_in_dc.jpg", kGR8, "crop,contrast", 8807u, 0x1a89d80bu},
    {"trunc_prog_in_dc.jpg", kGR9, "", 8807u, 0x35aa2e40u},
    {"trunc_prog_in_dc.jpg", kGR9, "crop", 8807u, 0x83ef3762u},
    {"trunc_prog_in_dc.jpg", kGR9, "contrast", 8807u, 0x4ba3e6dbu},
    {"trunc_prog_in_dc.jpg", kGR9, "crop,contrast", 8807u, 0x4538cfecu},
    {"trunc_prog_in_dc.jpg", kGR10, "", 8824u, 0xef2eade5u},
    {"trunc_prog_in_dc.jpg", kGR10, "crop", 8824u, 0xfc1f58cau},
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
    {"base_gray_odd_333x197.jpg", "", 160, 120, 0xca6c4877u},
    {"base_gray_odd_333x197.jpg", "crop", 160, 120, 0x072a69ecu},
    {"base_gray_odd_333x197.jpg", "contrast", 160, 120, 0x465c7bd5u},
    {"base_gray_odd_333x197.jpg", "size=100x75", 100, 75, 0x10e29dcau},
    {"base_gray_odd_333x197.jpg", "size=33x200", 33, 200, 0x6f90cc2fu},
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
    {"prog_tiny_64x48.jpg", "", 160, 120, 0x8c87c02cu},
    {"prog_tiny_64x48.jpg", "crop", 160, 120, 0x8c87c02cu},
    {"prog_tiny_64x48.jpg", "contrast", 160, 120, 0x817289b0u},
    {"prog_tiny_64x48.jpg", "size=100x75", 100, 75, 0x8c5a1e2bu},
    {"prog_tiny_64x48.jpg", "size=33x200", 33, 200, 0xc1ec496fu},
    {"trunc_prog_in_dc.jpg", "", 160, 120, 0x833eba83u},
    {"trunc_prog_in_dc.jpg", "crop", 160, 120, 0x833eba83u},
    {"trunc_prog_in_dc.jpg", "contrast", 160, 120, 0x6b24b441u},
    {"trunc_prog_in_dc.jpg", "size=100x75", 100, 75, 0xd1cb770cu},
    {"trunc_prog_in_dc.jpg", "size=33x200", 33, 200, 0xa846ead1u},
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
