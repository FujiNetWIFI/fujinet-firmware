// lib/image: decoders, resampler, the output description string and the indexed screen
// format. The images in image_corpus/ are synthetic, generated for these tests. The golden
// CRCs assume -ffp-contract=off.
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include "Canvas.h"
#include "ImageConversion.h"
#include "ImageDecoder.h"
#include "ImageLimits.h"
#include "ImageReader.h"
#include "ImageSpec.h"
#include "JPEGMarker.h"
#include "Resampler.h"
#include "YCC.h"
#include "atari/AtariPalette.h"
#include "global_types.h"

#include <atomic>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <string>
#include <type_traits>
#include <vector>

namespace {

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

struct Result
{
    IMAGE_ERROR error = IMAGE_ERROR::NONE;
    std::vector<uint8_t> packet;
};

Result convert_bytes(const std::vector<uint8_t> &bytes, const char *text = "")
{
    Result result;
    ImageSpec spec;
    result.error = spec.parse(text);
    if (result.error != IMAGE_ERROR::NONE)
        return result;
    MemorySource source(bytes);
    ImageConversion job(source, spec);
    result.error = job.run(g_neverCancel);
    if (result.error == IMAGE_ERROR::NONE)
        result.packet.assign(job.data(), job.data() + job.size());
    return result;
}

Result convert_file(const char *name, const char *text = "")
{ return convert_bytes(read_corpus(name), text); }

ImageSpec parsed(const char *text)
{
    ImageSpec spec;
    REQUIRE_MESSAGE(spec.parse(text) == IMAGE_ERROR::NONE, text);
    return spec;
}

void append_be32(std::vector<uint8_t> &out, uint32_t value)
{
    for (int shift = 24; shift >= 0; shift -= 8)
        out.push_back(static_cast<uint8_t>(value >> shift));
}

void append_chunk(std::vector<uint8_t> &png, const char *type,
                  const std::vector<uint8_t> &data)
{
    append_be32(png, static_cast<uint32_t>(data.size()));
    std::vector<uint8_t> body(type, type + 4);
    body.insert(body.end(), data.begin(), data.end());
    png.insert(png.end(), body.begin(), body.end());
    append_be32(png, crc32_of(body.data(), body.size()));
}

// An RGB PNG whose zlib stream holds the rows uncompressed, so a test controls every pixel.
std::vector<uint8_t> make_png(int width, int height, const std::vector<uint8_t> &rgb)
{
    std::vector<uint8_t> raw;
    for (int row = 0; row < height; row++)
    {
        raw.push_back(0);
        raw.insert(raw.end(), rgb.begin() + static_cast<size_t>(row) * width * 3,
                   rgb.begin() + static_cast<size_t>(row + 1) * width * 3);
    }
    std::vector<uint8_t> zlib = {0x78, 0x01};
    for (size_t pos = 0; pos < raw.size() || pos == 0;)
    {
        const size_t count = std::min<size_t>(65535, raw.size() - pos);
        const bool last = pos + count == raw.size();
        zlib.push_back(last ? 1 : 0);
        zlib.push_back(static_cast<uint8_t>(count));
        zlib.push_back(static_cast<uint8_t>(count >> 8));
        zlib.push_back(static_cast<uint8_t>(~count));
        zlib.push_back(static_cast<uint8_t>(~count >> 8));
        zlib.insert(zlib.end(), raw.begin() + pos, raw.begin() + pos + count);
        pos += count;
        if (last)
            break;
    }
    uint32_t sumA = 1, sumB = 0;
    for (uint8_t byte : raw)
    {
        sumA = (sumA + byte) % 65521;
        sumB = (sumB + sumA) % 65521;
    }
    append_be32(zlib, (sumB << 16) | sumA);

    std::vector<uint8_t> png = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
    std::vector<uint8_t> header;
    append_be32(header, static_cast<uint32_t>(width));
    append_be32(header, static_cast<uint32_t>(height));
    header.insert(header.end(), {8, 2, 0, 0, 0});
    append_chunk(png, "IHDR", header);
    append_chunk(png, "IDAT", zlib);
    append_chunk(png, "IEND", {});
    return png;
}

// Pixels from a small deterministic generator.
std::vector<uint8_t> noise_png(int width, int height)
{
    std::vector<uint8_t> rgb(static_cast<size_t>(width) * height * 3);
    uint32_t state = 12345;
    for (uint8_t &byte : rgb)
    {
        state = state * 1664525u + 1013904223u;
        byte = static_cast<uint8_t>(state >> 24);
    }
    return make_png(width, height, rgb);
}

std::vector<uint8_t> noise_rgb(int width, int height)
{
    std::vector<uint8_t> rgb(static_cast<size_t>(width) * height * 3);
    uint32_t state = 12345;
    for (uint8_t &byte : rgb)
    {
        state = state * 1664525u + 1013904223u;
        byte = static_cast<uint8_t>(state >> 24);
    }
    return rgb;
}

// The pixel values of a packed frame, one per byte.
std::vector<uint8_t> unpack(const uint8_t *frame, int width, int height, int bits)
{
    std::vector<uint8_t> values;
    const size_t rowBytes = (static_cast<size_t>(width) * bits + 7) / 8;
    for (int posY = 0; posY < height; posY++)
        for (int posX = 0; posX < width; posX++)
        {
            const int perByte = 8 / bits;
            const int shift = 8 - bits * (posX % perByte + 1);
            values.push_back((frame[posY * rowBytes + posX / perByte] >> shift) &
                             ((1 << bits) - 1));
        }
    return values;
}

// Which of the colors a pixel is nearest to, as the ditherer judges it.
int nearest_color(const uint8_t *pixel, const std::vector<uint8_t> &colors)
{
    const YCC want = to_ycc(pixel[0], pixel[1], pixel[2]);
    int best = 0;
    float bestDist = 3.4e38f;
    for (size_t idx = 0; idx < colors.size() / 3; idx++)
    {
        const YCC have = to_ycc(colors[idx * 3], colors[idx * 3 + 1], colors[idx * 3 + 2]);
        const float dist = ycc_dist2(want, have, 1.5f);
        if (dist < bestDist)
        {
            best = static_cast<int>(idx);
            bestDist = dist;
        }
    }
    return best;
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
    const char *spec;
    size_t length;
    uint32_t crc;
};

// One packet per image and description.
const Golden kGolden[] = {
    {"gif_global.gif", "format=atari-gr8;size=320,220;fit=contain;contrast=off", 8800u,
     0x20fdf8efu},
    {"gif_global.gif", "format=atari-gr8;size=320,220;contrast=off", 8800u, 0x308264a7u},
    {"gif_global.gif", "format=atari-gr8;size=320,220;fit=contain", 8800u, 0x8c675527u},
    {"gif_global.gif", "format=atari-gr8;size=320,220", 8800u, 0x9e95b2d3u},
    {"gif_global.gif", "format=atari-gr9;size=80,220;fit=contain;contrast=off", 8800u,
     0x1e2a95eeu},
    {"gif_global.gif", "format=atari-gr9;size=80,220;contrast=off", 8800u, 0x30e27b6du},
    {"gif_global.gif", "format=atari-gr9;size=80,220;fit=contain", 8800u, 0x34a9fd56u},
    {"gif_global.gif", "format=atari-gr9;size=80,220", 8800u, 0x19de7c03u},
    {"gif_global.gif", "format=atari-gr10;size=80,220;fit=contain", 8809u, 0xbbe71b66u},
    {"gif_global.gif", "format=atari-gr10;size=80,220", 8809u, 0xd2eeedd5u},
    {"gif_interlaced.gif", "format=atari-gr8;size=320,220;fit=contain;contrast=off", 8800u,
     0x20fdf8efu},
    {"gif_interlaced.gif", "format=atari-gr8;size=320,220;contrast=off", 8800u, 0x308264a7u},
    {"gif_interlaced.gif", "format=atari-gr8;size=320,220;fit=contain", 8800u, 0x8c675527u},
    {"gif_interlaced.gif", "format=atari-gr8;size=320,220", 8800u, 0x9e95b2d3u},
    {"gif_interlaced.gif", "format=atari-gr9;size=80,220;fit=contain;contrast=off", 8800u,
     0x1e2a95eeu},
    {"gif_interlaced.gif", "format=atari-gr9;size=80,220;contrast=off", 8800u, 0x30e27b6du},
    {"gif_interlaced.gif", "format=atari-gr9;size=80,220;fit=contain", 8800u, 0x34a9fd56u},
    {"gif_interlaced.gif", "format=atari-gr9;size=80,220", 8800u, 0x19de7c03u},
    {"gif_interlaced.gif", "format=atari-gr10;size=80,220;fit=contain", 8809u, 0xbbe71b66u},
    {"gif_interlaced.gif", "format=atari-gr10;size=80,220", 8809u, 0xd2eeedd5u},
    {"gif_transparent.gif", "format=atari-gr8;size=320,220;fit=contain;contrast=off", 8800u,
     0xe6bfaf46u},
    {"gif_transparent.gif", "format=atari-gr8;size=320,220;contrast=off", 8800u, 0x6316c96bu},
    {"gif_transparent.gif", "format=atari-gr8;size=320,220;fit=contain", 8800u, 0x36cb683cu},
    {"gif_transparent.gif", "format=atari-gr8;size=320,220", 8800u, 0x673b1cd7u},
    {"gif_transparent.gif", "format=atari-gr9;size=80,220;fit=contain;contrast=off", 8800u,
     0x942f8e26u},
    {"gif_transparent.gif", "format=atari-gr9;size=80,220;contrast=off", 8800u, 0x844d8be2u},
    {"gif_transparent.gif", "format=atari-gr9;size=80,220;fit=contain", 8800u, 0x6593e5aeu},
    {"gif_transparent.gif", "format=atari-gr9;size=80,220", 8800u, 0xad9e1238u},
    {"gif_transparent.gif", "format=atari-gr10;size=80,220;fit=contain", 8809u, 0x19fad158u},
    {"gif_transparent.gif", "format=atari-gr10;size=80,220", 8809u, 0xe142e9fbu},
    {"jpeg_odd_333x197.jpg", "format=atari-gr8;size=320,220;fit=contain;contrast=off", 8800u,
     0x50297f38u},
    {"jpeg_odd_333x197.jpg", "format=atari-gr8;size=320,220;contrast=off", 8800u, 0x126fb509u},
    {"jpeg_odd_333x197.jpg", "format=atari-gr8;size=320,220;fit=contain", 8800u, 0x0d57d8d0u},
    {"jpeg_odd_333x197.jpg", "format=atari-gr8;size=320,220", 8800u, 0x5f35bf69u},
    {"jpeg_odd_333x197.jpg", "format=atari-gr9;size=80,220;fit=contain;contrast=off", 8800u,
     0xf325a43eu},
    {"jpeg_odd_333x197.jpg", "format=atari-gr9;size=80,220;contrast=off", 8800u, 0x1c431722u},
    {"jpeg_odd_333x197.jpg", "format=atari-gr9;size=80,220;fit=contain", 8800u, 0xa6b86cecu},
    {"jpeg_odd_333x197.jpg", "format=atari-gr9;size=80,220", 8800u, 0xc1b1f130u},
    {"jpeg_odd_333x197.jpg", "format=atari-gr10;size=80,220;fit=contain", 8809u, 0x802d79b4u},
    {"jpeg_odd_333x197.jpg", "format=atari-gr10;size=80,220", 8809u, 0xe104bd28u},
    {"jpeg_tall_100x900.jpg", "format=atari-gr8;size=320,220;fit=contain;contrast=off", 8800u,
     0x950c92d8u},
    {"jpeg_tall_100x900.jpg", "format=atari-gr8;size=320,220;contrast=off", 8800u,
     0xa435aa41u},
    {"jpeg_tall_100x900.jpg", "format=atari-gr8;size=320,220;fit=contain", 8800u, 0xc5f04959u},
    {"jpeg_tall_100x900.jpg", "format=atari-gr8;size=320,220", 8800u, 0x95c6c0a7u},
    {"jpeg_tall_100x900.jpg", "format=atari-gr9;size=80,220;fit=contain;contrast=off", 8800u,
     0x6310e265u},
    {"jpeg_tall_100x900.jpg", "format=atari-gr9;size=80,220;contrast=off", 8800u, 0xb18d5417u},
    {"jpeg_tall_100x900.jpg", "format=atari-gr9;size=80,220;fit=contain", 8800u, 0x1f7bc943u},
    {"jpeg_tall_100x900.jpg", "format=atari-gr9;size=80,220", 8800u, 0xc6427248u},
    {"jpeg_tall_100x900.jpg", "format=atari-gr10;size=80,220;fit=contain", 8809u, 0xb702c6f0u},
    {"jpeg_tall_100x900.jpg", "format=atari-gr10;size=80,220", 8809u, 0x1fe8cbc3u},
    {"jpeg_tiny_64x48.jpg", "format=atari-gr8;size=320,220;fit=contain;contrast=off", 8800u,
     0xbe876ca4u},
    {"jpeg_tiny_64x48.jpg", "format=atari-gr8;size=320,220;contrast=off", 8800u, 0x29fa2e01u},
    {"jpeg_tiny_64x48.jpg", "format=atari-gr8;size=320,220;fit=contain", 8800u, 0xc5603e54u},
    {"jpeg_tiny_64x48.jpg", "format=atari-gr8;size=320,220", 8800u, 0x4fd5538eu},
    {"jpeg_tiny_64x48.jpg", "format=atari-gr9;size=80,220;fit=contain;contrast=off", 8800u,
     0x0ebdcc97u},
    {"jpeg_tiny_64x48.jpg", "format=atari-gr9;size=80,220;contrast=off", 8800u, 0xb5e1e0afu},
    {"jpeg_tiny_64x48.jpg", "format=atari-gr9;size=80,220;fit=contain", 8800u, 0xf0d1ebaeu},
    {"jpeg_tiny_64x48.jpg", "format=atari-gr9;size=80,220", 8800u, 0x9f6c7f1au},
    {"jpeg_tiny_64x48.jpg", "format=atari-gr10;size=80,220;fit=contain", 8809u, 0xbcd520e2u},
    {"jpeg_tiny_64x48.jpg", "format=atari-gr10;size=80,220", 8809u, 0x789ff263u},
    {"png_adam7_pal4.png", "format=atari-gr8;size=320,220;fit=contain;contrast=off", 8800u,
     0xf216681au},
    {"png_adam7_pal4.png", "format=atari-gr8;size=320,220;contrast=off", 8800u, 0x98c95cd3u},
    {"png_adam7_pal4.png", "format=atari-gr8;size=320,220;fit=contain", 8800u, 0x9212c6f4u},
    {"png_adam7_pal4.png", "format=atari-gr8;size=320,220", 8800u, 0x9be910ecu},
    {"png_adam7_pal4.png", "format=atari-gr9;size=80,220;fit=contain;contrast=off", 8800u,
     0xb1664843u},
    {"png_adam7_pal4.png", "format=atari-gr9;size=80,220;contrast=off", 8800u, 0xb90393b3u},
    {"png_adam7_pal4.png", "format=atari-gr9;size=80,220;fit=contain", 8800u, 0xfb9c02f4u},
    {"png_adam7_pal4.png", "format=atari-gr9;size=80,220", 8800u, 0x3179d8e4u},
    {"png_adam7_pal4.png", "format=atari-gr10;size=80,220;fit=contain", 8809u, 0xbce6f13au},
    {"png_adam7_pal4.png", "format=atari-gr10;size=80,220", 8809u, 0xdb1563f5u},
    {"png_gray2.png", "format=atari-gr8;size=320,220;fit=contain;contrast=off", 8800u,
     0x92afbdcdu},
    {"png_gray2.png", "format=atari-gr8;size=320,220;contrast=off", 8800u, 0xec004c64u},
    {"png_gray2.png", "format=atari-gr8;size=320,220;fit=contain", 8800u, 0x08197d14u},
    {"png_gray2.png", "format=atari-gr8;size=320,220", 8800u, 0x15135cf9u},
    {"png_gray2.png", "format=atari-gr9;size=80,220;fit=contain;contrast=off", 8800u,
     0x71db30b3u},
    {"png_gray2.png", "format=atari-gr9;size=80,220;contrast=off", 8800u, 0xd3a3f5ecu},
    {"png_gray2.png", "format=atari-gr9;size=80,220;fit=contain", 8800u, 0x75049655u},
    {"png_gray2.png", "format=atari-gr9;size=80,220", 8800u, 0x8f4638f8u},
    {"png_gray2.png", "format=atari-gr10;size=80,220;fit=contain", 8809u, 0xc7db323cu},
    {"png_gray2.png", "format=atari-gr10;size=80,220", 8809u, 0x7c9ad294u},
    {"png_pal4_trns.png", "format=atari-gr8;size=320,220;fit=contain;contrast=off", 8800u,
     0x2e05b7c3u},
    {"png_pal4_trns.png", "format=atari-gr8;size=320,220;contrast=off", 8800u, 0x66fe73a7u},
    {"png_pal4_trns.png", "format=atari-gr8;size=320,220;fit=contain", 8800u, 0xe1330b8fu},
    {"png_pal4_trns.png", "format=atari-gr8;size=320,220", 8800u, 0x54d44c2fu},
    {"png_pal4_trns.png", "format=atari-gr9;size=80,220;fit=contain;contrast=off", 8800u,
     0xddd15d71u},
    {"png_pal4_trns.png", "format=atari-gr9;size=80,220;contrast=off", 8800u, 0xf15620cau},
    {"png_pal4_trns.png", "format=atari-gr9;size=80,220;fit=contain", 8800u, 0x5030ad26u},
    {"png_pal4_trns.png", "format=atari-gr9;size=80,220", 8800u, 0x6b9e2753u},
    {"png_pal4_trns.png", "format=atari-gr10;size=80,220;fit=contain", 8809u, 0xa57fb3f3u},
    {"png_pal4_trns.png", "format=atari-gr10;size=80,220", 8809u, 0x2c241db8u},
    {"png_tiny_64x48.png", "format=atari-gr8;size=320,220;fit=contain;contrast=off", 8800u,
     0x885d4b0fu},
    {"png_tiny_64x48.png", "format=atari-gr8;size=320,220;contrast=off", 8800u, 0xd7ecc3d3u},
    {"png_tiny_64x48.png", "format=atari-gr8;size=320,220;fit=contain", 8800u, 0x435de315u},
    {"png_tiny_64x48.png", "format=atari-gr8;size=320,220", 8800u, 0xd7eb2bb8u},
    {"png_tiny_64x48.png", "format=atari-gr9;size=80,220;fit=contain;contrast=off", 8800u,
     0x16b00253u},
    {"png_tiny_64x48.png", "format=atari-gr9;size=80,220;contrast=off", 8800u, 0x0397321cu},
    {"png_tiny_64x48.png", "format=atari-gr9;size=80,220;fit=contain", 8800u, 0x172e04adu},
    {"png_tiny_64x48.png", "format=atari-gr9;size=80,220", 8800u, 0x2dbb2293u},
    {"png_tiny_64x48.png", "format=atari-gr10;size=80,220;fit=contain", 8809u, 0x28f0ba48u},
    {"png_tiny_64x48.png", "format=atari-gr10;size=80,220", 8809u, 0xb3775ed3u},
    {"base_gray_odd_333x197.jpg", "format=atari-gr8;size=320,220;fit=contain;contrast=off",
     8800u, 0x27a886a1u},
    {"base_gray_odd_333x197.jpg", "format=atari-gr8;size=320,220;contrast=off", 8800u,
     0xecb6c46cu},
    {"base_gray_odd_333x197.jpg", "format=atari-gr8;size=320,220;fit=contain", 8800u,
     0xf37e323cu},
    {"base_gray_odd_333x197.jpg", "format=atari-gr8;size=320,220", 8800u, 0xd7671311u},
    {"base_gray_odd_333x197.jpg", "format=atari-gr9;size=80,220;fit=contain;contrast=off",
     8800u, 0xa9322e29u},
    {"base_gray_odd_333x197.jpg", "format=atari-gr9;size=80,220;contrast=off", 8800u,
     0x86f789e8u},
    {"base_gray_odd_333x197.jpg", "format=atari-gr9;size=80,220;fit=contain", 8800u,
     0xae505f42u},
    {"base_gray_odd_333x197.jpg", "format=atari-gr9;size=80,220", 8800u, 0x4a62af8fu},
    {"base_gray_odd_333x197.jpg", "format=atari-gr10;size=80,220;fit=contain", 8809u,
     0x71eb3980u},
    {"base_gray_odd_333x197.jpg", "format=atari-gr10;size=80,220", 8809u, 0x44c6c97du},
    {"prog_tiny_64x48.jpg", "format=atari-gr8;size=320,220;fit=contain;contrast=off", 8800u,
     0x3f659967u},
    {"prog_tiny_64x48.jpg", "format=atari-gr8;size=320,220;contrast=off", 8800u, 0x9a7a9337u},
    {"prog_tiny_64x48.jpg", "format=atari-gr8;size=320,220;fit=contain", 8800u, 0x5e7b01dbu},
    {"prog_tiny_64x48.jpg", "format=atari-gr8;size=320,220", 8800u, 0xee14f960u},
    {"prog_tiny_64x48.jpg", "format=atari-gr9;size=80,220;fit=contain;contrast=off", 8800u,
     0x1a56aae8u},
    {"prog_tiny_64x48.jpg", "format=atari-gr9;size=80,220;contrast=off", 8800u, 0x4265aa44u},
    {"prog_tiny_64x48.jpg", "format=atari-gr9;size=80,220;fit=contain", 8800u, 0xb4dc91fau},
    {"prog_tiny_64x48.jpg", "format=atari-gr9;size=80,220", 8800u, 0xf00e083bu},
    {"prog_tiny_64x48.jpg", "format=atari-gr10;size=80,220;fit=contain", 8809u, 0x1fb7ea3au},
    {"prog_tiny_64x48.jpg", "format=atari-gr10;size=80,220", 8809u, 0xb2c14511u},
    {"trunc_prog_in_dc.jpg", "format=atari-gr8;size=320,220;fit=contain;contrast=off", 8800u,
     0x48abee78u},
    {"trunc_prog_in_dc.jpg", "format=atari-gr8;size=320,220;contrast=off", 8800u, 0x6ccb8e3cu},
    {"trunc_prog_in_dc.jpg", "format=atari-gr8;size=320,220;fit=contain", 8800u, 0x49e5bd33u},
    {"trunc_prog_in_dc.jpg", "format=atari-gr8;size=320,220", 8800u, 0xb3553fa1u},
    {"trunc_prog_in_dc.jpg", "format=atari-gr9;size=80,220;fit=contain;contrast=off", 8800u,
     0x30211feau},
    {"trunc_prog_in_dc.jpg", "format=atari-gr9;size=80,220;contrast=off", 8800u, 0x45696265u},
    {"trunc_prog_in_dc.jpg", "format=atari-gr9;size=80,220;fit=contain", 8800u, 0xdd02ea33u},
    {"trunc_prog_in_dc.jpg", "format=atari-gr9;size=80,220", 8800u, 0xcd6631b0u},
    {"trunc_prog_in_dc.jpg", "format=atari-gr10;size=80,220;fit=contain", 8809u, 0xba8b564eu},
    {"trunc_prog_in_dc.jpg", "format=atari-gr10;size=80,220", 8809u, 0xef8011e2u},
};

} // namespace

TEST_CASE("packets match the recorded ones")
{
    for (const Golden &golden : kGolden)
    {
        CAPTURE(golden.file);
        CAPTURE(golden.spec);
        Result result = convert_file(golden.file, golden.spec);
        REQUIRE(result.error == IMAGE_ERROR::NONE);
        CHECK(result.packet.size() == golden.length);
        CHECK(crc32_of(result.packet.data(), result.packet.size()) == golden.crc);
    }
}

struct MonoGolden
{
    const char *file;
    const char *spec;
    int width;
    int height;
    uint32_t crc;
};

// Mono packets: ((width + 7) / 8) * height bytes, whatever the image.
const MonoGolden kMonoGolden[] = {
    {"gif_global.gif", "size=160,120;fit=contain;contrast=off", 160, 120, 0x324b04a1u},
    {"gif_global.gif", "size=160,120;contrast=off", 160, 120, 0x324b04a1u},
    {"gif_global.gif", "size=160,120;fit=contain", 160, 120, 0xa34c8b9eu},
    {"gif_global.gif", "size=100,75;fit=contain;contrast=off", 100, 75, 0xb7e7ac1cu},
    {"gif_global.gif", "size=33,200;fit=contain;contrast=off", 33, 200, 0x95085d81u},
    {"gif_interlaced.gif", "size=160,120;fit=contain;contrast=off", 160, 120, 0x324b04a1u},
    {"gif_interlaced.gif", "size=160,120;contrast=off", 160, 120, 0x324b04a1u},
    {"gif_interlaced.gif", "size=160,120;fit=contain", 160, 120, 0xa34c8b9eu},
    {"gif_interlaced.gif", "size=100,75;fit=contain;contrast=off", 100, 75, 0xb7e7ac1cu},
    {"gif_interlaced.gif", "size=33,200;fit=contain;contrast=off", 33, 200, 0x95085d81u},
    {"gif_transparent.gif", "size=160,120;fit=contain;contrast=off", 160, 120, 0x9829b173u},
    {"gif_transparent.gif", "size=160,120;contrast=off", 160, 120, 0x9829b173u},
    {"gif_transparent.gif", "size=160,120;fit=contain", 160, 120, 0x54fd1818u},
    {"gif_transparent.gif", "size=100,75;fit=contain;contrast=off", 100, 75, 0x69406c64u},
    {"gif_transparent.gif", "size=33,200;fit=contain;contrast=off", 33, 200, 0xaabb1071u},
    {"jpeg_odd_333x197.jpg", "size=160,120;fit=contain;contrast=off", 160, 120, 0xafd3c87du},
    {"jpeg_odd_333x197.jpg", "size=160,120;contrast=off", 160, 120, 0x63db524fu},
    {"jpeg_odd_333x197.jpg", "size=160,120;fit=contain", 160, 120, 0xd958d493u},
    {"jpeg_odd_333x197.jpg", "size=100,75;fit=contain;contrast=off", 100, 75, 0x2a15b1aau},
    {"jpeg_odd_333x197.jpg", "size=33,200;fit=contain;contrast=off", 33, 200, 0x93d3e419u},
    {"jpeg_tall_100x900.jpg", "size=160,120;fit=contain;contrast=off", 160, 120, 0x4ce09802u},
    {"jpeg_tall_100x900.jpg", "size=160,120;contrast=off", 160, 120, 0xd87beddau},
    {"jpeg_tall_100x900.jpg", "size=160,120;fit=contain", 160, 120, 0xa9883aa1u},
    {"jpeg_tall_100x900.jpg", "size=100,75;fit=contain;contrast=off", 100, 75, 0xcebf8720u},
    {"jpeg_tall_100x900.jpg", "size=33,200;fit=contain;contrast=off", 33, 200, 0x447dbd10u},
    {"jpeg_tiny_64x48.jpg", "size=160,120;fit=contain;contrast=off", 160, 120, 0x4401073fu},
    {"jpeg_tiny_64x48.jpg", "size=160,120;contrast=off", 160, 120, 0x4401073fu},
    {"jpeg_tiny_64x48.jpg", "size=160,120;fit=contain", 160, 120, 0x80600202u},
    {"jpeg_tiny_64x48.jpg", "size=100,75;fit=contain;contrast=off", 100, 75, 0x4ff62273u},
    {"jpeg_tiny_64x48.jpg", "size=33,200;fit=contain;contrast=off", 33, 200, 0x93f1134fu},
    {"png_adam7_pal4.png", "size=160,120;fit=contain;contrast=off", 160, 120, 0x9a28e663u},
    {"png_adam7_pal4.png", "size=160,120;contrast=off", 160, 120, 0x9a28e663u},
    {"png_adam7_pal4.png", "size=160,120;fit=contain", 160, 120, 0xf49fe7c9u},
    {"png_adam7_pal4.png", "size=100,75;fit=contain;contrast=off", 100, 75, 0xad54a863u},
    {"png_adam7_pal4.png", "size=33,200;fit=contain;contrast=off", 33, 200, 0x47c95d7bu},
    {"png_gray2.png", "size=160,120;fit=contain;contrast=off", 160, 120, 0x1a847f82u},
    {"png_gray2.png", "size=160,120;contrast=off", 160, 120, 0x1a847f82u},
    {"png_gray2.png", "size=160,120;fit=contain", 160, 120, 0x33010a8cu},
    {"png_gray2.png", "size=100,75;fit=contain;contrast=off", 100, 75, 0x1e37645eu},
    {"png_gray2.png", "size=33,200;fit=contain;contrast=off", 33, 200, 0x2aaf8535u},
    {"png_pal4_trns.png", "size=160,120;fit=contain;contrast=off", 160, 120, 0x6d8ce954u},
    {"png_pal4_trns.png", "size=160,120;contrast=off", 160, 120, 0x6d8ce954u},
    {"png_pal4_trns.png", "size=160,120;fit=contain", 160, 120, 0x20956f62u},
    {"png_pal4_trns.png", "size=100,75;fit=contain;contrast=off", 100, 75, 0xc976be79u},
    {"png_pal4_trns.png", "size=33,200;fit=contain;contrast=off", 33, 200, 0xcc9d70efu},
    {"png_tiny_64x48.png", "size=160,120;fit=contain;contrast=off", 160, 120, 0xa6470ec8u},
    {"png_tiny_64x48.png", "size=160,120;contrast=off", 160, 120, 0xa6470ec8u},
    {"png_tiny_64x48.png", "size=160,120;fit=contain", 160, 120, 0x1b75da5cu},
    {"png_tiny_64x48.png", "size=100,75;fit=contain;contrast=off", 100, 75, 0xb79f7685u},
    {"png_tiny_64x48.png", "size=33,200;fit=contain;contrast=off", 33, 200, 0x6ddbc6e8u},
    {"base_gray_odd_333x197.jpg", "size=160,120;fit=contain;contrast=off", 160, 120,
     0x909a8486u},
    {"base_gray_odd_333x197.jpg", "size=160,120;contrast=off", 160, 120, 0x740da480u},
    {"base_gray_odd_333x197.jpg", "size=160,120;fit=contain", 160, 120, 0x611ed124u},
    {"base_gray_odd_333x197.jpg", "size=100,75;fit=contain;contrast=off", 100, 75,
     0xcac4d77au},
    {"base_gray_odd_333x197.jpg", "size=33,200;fit=contain;contrast=off", 33, 200,
     0x69225f56u},
    {"prog_tiny_64x48.jpg", "size=160,120;fit=contain;contrast=off", 160, 120, 0x778d5895u},
    {"prog_tiny_64x48.jpg", "size=160,120;contrast=off", 160, 120, 0x778d5895u},
    {"prog_tiny_64x48.jpg", "size=160,120;fit=contain", 160, 120, 0x4b581446u},
    {"prog_tiny_64x48.jpg", "size=100,75;fit=contain;contrast=off", 100, 75, 0x5f661662u},
    {"prog_tiny_64x48.jpg", "size=33,200;fit=contain;contrast=off", 33, 200, 0xdb7c63fau},
    {"trunc_prog_in_dc.jpg", "size=160,120;fit=contain;contrast=off", 160, 120, 0x80683fa7u},
    {"trunc_prog_in_dc.jpg", "size=160,120;contrast=off", 160, 120, 0x80683fa7u},
    {"trunc_prog_in_dc.jpg", "size=160,120;fit=contain", 160, 120, 0x583ccbc8u},
    {"trunc_prog_in_dc.jpg", "size=100,75;fit=contain;contrast=off", 100, 75, 0x4df2f8f5u},
    {"trunc_prog_in_dc.jpg", "size=33,200;fit=contain;contrast=off", 33, 200, 0x207f07e3u},
};

TEST_CASE("mono packets match the recorded ones")
{
    for (const MonoGolden &golden : kMonoGolden)
    {
        CAPTURE(golden.file);
        CAPTURE(golden.spec);
        Result result = convert_file(golden.file, golden.spec);
        REQUIRE(result.error == IMAGE_ERROR::NONE);
        const size_t rowBytes = static_cast<size_t>(golden.width + 7) / 8;
        REQUIRE(result.packet.size() == rowBytes * golden.height);
        const unsigned padding = golden.width % 8 == 0 ? 0u : 0xFFu >> (golden.width % 8);
        for (int row = 0; row < golden.height; row++)
            CHECK((result.packet[row * rowBytes + rowBytes - 1] & padding) == 0u);
        CHECK(crc32_of(result.packet.data(), result.packet.size()) == golden.crc);
    }
}

TEST_CASE("the empty description is 160 x 120 mono")
{
    std::vector<uint8_t> bytes = read_corpus("png_tiny_64x48.png");
    CHECK(convert_bytes(bytes).packet.size() == 2400);
    CHECK(ImageSpec() == parsed(""));
    CHECK(ImageSpec().fit() == PictureFit());
    CHECK(ImageSpec().fit().size.width == 160);
    CHECK(ImageSpec().fit().size.height == 120);
    CHECK(ImageSpec().fit().choice.mode == FIT_MODE::COVER);
    CHECK(ImageSpec().fit().choice.anchor == Anchor());
    CHECK(convert_bytes(bytes, "size=8,8;fit=contain").packet.size() == 8);
    CHECK(convert_bytes(bytes, "size=9,3;fit=contain").packet.size() == 6);
    CHECK(convert_bytes(bytes, "size=2048,2048").packet.size() == 256 * 2048);
    CHECK(convert_bytes(bytes, "contrast=off;size=16,2").packet.size() == 4);
    CHECK(convert_bytes(bytes, "size=8,8;fit=contain").packet !=
          convert_bytes(bytes, "size=8,8").packet);
}

TEST_CASE("the preset sizes make the packets they should")
{
    struct Case
    {
        const char *spec;
        size_t bytes;
    };
    const Case cases[] = {{"format=atari-gr8", 7680},
                          {"format=atari-gr9", 7680},
                          {"format=atari-gr10", 9 + 7680},
                          {"format=atari-gr15", 4 + 7680},
                          {"format=atari-thumb", 5 + 40}};
    for (const Case &item : cases)
    {
        CAPTURE(item.spec);
        for (const char *name :
             {"jpeg_tiny_64x48.jpg", "png_gray2.png", "jpeg_tall_100x900.jpg"})
        {
            CAPTURE(name);
            Result result = convert_file(name, item.spec);
            REQUIRE(result.error == IMAGE_ERROR::NONE);
            CHECK(result.packet.size() == item.bytes);
            CHECK(convert_file(name, item.spec).packet == result.packet);
        }
    }
}

TEST_CASE("every setting is taken or refused")
{
    for (const char *good : {"",
                             ";",
                             " ; ; ",
                             "format=atari-gr8",
                             "format=atari-thumb",
                             "pixel=1,1",
                             "pixel=255,255",
                             "palette=mono",
                             "palette=atari-gray",
                             "palette=atari;colors=2",
                             "palette=atari;colors=16",
                             "palette=000000,ffffff",
                             "palette=000000,FFFFFF,ff0000",
                             "palette=mono;colors=2",
                             "palette=atari-gray;colors=8",
                             "palette=000000,ffffff;colors=2;bg=1",
                             "palette=atari;colors=15;planes=1",
                             "palette=atari;colors=4;bg=255",
                             "planes=0",
                             "palette=000000,ff0000,00ff00;planes=1",
                             "planes=1;bg=1",
                             "dither=fs",
                             "dither=none",
                             "contrast=on",
                             "contrast=off",
                             "header",
                             "colors=2;palette=atari",
                             "bg=0;planes=1"})
    {
        CAPTURE(good);
        ImageSpec spec;
        CHECK(spec.parse(good) == IMAGE_ERROR::NONE);
    }
    for (const char *bad :
         {"bogus",
          "format",
          "format=",
          "format=bogus",
          "format=atari-gr8;format=atari-gr9",
          "format=atari-gr8;format=atari-gr8",
          "pixel",
          "pixel=1",
          "pixel=0,1",
          "pixel=1,0",
          "pixel=256,1",
          "pixel=1,2,3",
          "pixel=a,b",
          "palette",
          "palette=",
          "palette=bogus",
          "palette=000000",
          "palette=000000,ffffff00",
          "palette=000000,gggggg",
          "palette=000000,-1-1-1",
          "palette=000000,0f0f0g",
          "palette=atari",
          "palette=mono;colors=3",
          "palette=000000,ffffff;colors=3",
          "palette=atari-gray;colors=9",
          "palette=atari;colors=1",
          "palette=atari;colors=17",
          "colors",
          "colors=",
          "colors=x",
          "colors=2.5",
          "colors=99999999999",
          "planes",
          "planes=2",
          "planes=x",
          "palette=atari;colors=16;planes=1",
          "bg",
          "bg=",
          "bg=256",
          "bg=-1",
          "bg=1.5",
          "bg=1",
          "bg=2;planes=1",
          "palette=atari-gray;colors=4;bg=16",
          "palette=atari;colors=4;bg=256",
          "palette=000000,ffffff;colors=2;planes=1",
          "dither",
          "dither=bogus",
          "dither=fs,none",
          "contrast",
          "contrast=maybe",
          "header=1",
          "header=",
          "palette=000000,111111,222222,333333,444444,555555,666666,777777,888888,"
          "999999,aaaaaa,bbbbbb,cccccc,dddddd,eeeeee,ffffff,000000"})
    {
        CAPTURE(bad);
        ImageSpec spec;
        CHECK(spec.parse(bad) == IMAGE_ERROR::UNSUPPORTED);
    }
}

TEST_CASE("size and fit are taken or refused")
{
    for (const char *good : {"size=1,1",         "size=2048,2048",
                             "size=80",          "size=,100",
                             "size=80,100",      "size=80,",
                             " size = 80 , ",    "size=2048",
                             "size=,2048",       "fit=fill",
                             "fit=cover",        "fit=contain",
                             "fit=none",         "fit=shrink",
                             "fit=cover,nw",     "fit=cover,n",
                             "fit=cover,ne",     "fit=cover,w",
                             "fit=cover,c",      "fit=cover,e",
                             "fit=cover,sw",     "fit=cover,s",
                             "fit=cover,se",     "fit=fill,nw",
                             "FIT=Contain, SE ", "size=10,20;fit=none,n"})
    {
        CAPTURE(good);
        ImageSpec spec;
        CHECK(spec.parse(good) == IMAGE_ERROR::NONE);
    }
    for (const char *bad : {"size",
                            "size=",
                            "size=,",
                            "size=1,2,3",
                            "size=0",
                            "size=,0",
                            "size=0,1",
                            "size=1,0",
                            "size=2049",
                            "size=,2049",
                            "size=1,2049",
                            "size=a",
                            "size=a,b",
                            "size=-5",
                            "size=+5,5",
                            "size=5 5,5",
                            "size=1e1,5",
                            "fit",
                            "fit=",
                            "fit=bogus",
                            "fit=1",
                            "fit=80,220",
                            "fit=cover,bogus",
                            "fit=cover,",
                            "fit=cover,n,s",
                            "fit=cover,nn",
                            "fit=cover,ns",
                            "fit=,nw",
                            "fit=nw",
                            "fit=fill,fill",
                            "fit=cover;fit=bogus",
                            "crop=0,0,1,1",
                            "centercrop=10",
                            "zoom",
                            "zoom=10,20",
                            "maxsize=10",
                            "minsize=10"})
    {
        CAPTURE(bad);
        ImageSpec spec;
        CHECK(spec.parse(bad) == IMAGE_ERROR::UNSUPPORTED);
    }
}

TEST_CASE("a size may leave out a side, and a written one replaces the preset's whole")
{
    CHECK(parsed("size=80").fit().size == PictureSize{80, 0});
    CHECK(parsed("size=,100").fit().size == PictureSize{0, 100});
    CHECK(parsed("size=80,").fit().size == PictureSize{80, 0});
    CHECK(parsed("size=80,100").fit().size == PictureSize{80, 100});
    CHECK(parsed("format=atari-gr9").fit().size == PictureSize{80, 192});
    CHECK(parsed("format=atari-gr9;size=80").fit().size == PictureSize{80, 0});
    CHECK(parsed("size=,100;format=atari-gr9").fit().size == PictureSize{0, 100});
    CHECK(parsed("format=atari-gr8;size=5,6").fit().size == PictureSize{5, 6});
    CHECK(parsed("format=atari-gr9;size=80").fit().pixel == PixelShape{4, 1});
}

TEST_CASE("a fit names a mode and an anchor, and a written one replaces the whole choice")
{
    CHECK(parsed("fit=fill").fit().choice == FitChoice{FIT_MODE::FILL, Anchor()});
    CHECK(parsed("fit=cover").fit().choice == FitChoice{FIT_MODE::COVER, Anchor()});
    CHECK(parsed("fit=contain").fit().choice == FitChoice{FIT_MODE::CONTAIN, Anchor()});
    CHECK(parsed("fit=none").fit().choice == FitChoice{FIT_MODE::NONE, Anchor()});
    CHECK(parsed("fit=shrink").fit().choice == FitChoice{FIT_MODE::SHRINK, Anchor()});
    CHECK(parsed("fit=none,nw").fit().choice.anchor == Anchor{ALIGN::START, ALIGN::START});
    CHECK(parsed("fit=none,se").fit().choice.anchor == Anchor{ALIGN::END, ALIGN::END});
    CHECK(parsed("fit=none,n").fit().choice.anchor == Anchor{ALIGN::CENTER, ALIGN::START});
    CHECK(parsed("fit=none,w").fit().choice.anchor == Anchor{ALIGN::START, ALIGN::CENTER});
    CHECK(parsed("fit=none,nw;fit=contain").fit().choice ==
          FitChoice{FIT_MODE::CONTAIN, Anchor()});
}

TEST_CASE("case, blanks and the Atari end of line are ignored")
{
    const ImageSpec plain =
        parsed("format=atari-gr9;size=80,220;fit=contain;contrast=off;header");
    CHECK(parsed("FORMAT=ATARI-GR9;Size=80,220;FIT=Contain;CONTRAST=Off;Header") == plain);
    CHECK(parsed(" format = atari-gr9 ; size = 80 , 220 ; fit = contain ; contrast = off ; "
                 "header ") == plain);
    CHECK(parsed("\t\r\nformat=atari-gr9\r\n;\tsize=80,\t220\n;fit=contain;contrast=off;;; "
                 "header\t;") == plain);
    CHECK(parsed("\x9b"
                 "format=atari-gr9\x9b;\x9b"
                 "size=80,220\x9b;fit=contain;contrast=\x9b"
                 "off;header\x9b") == plain);
    CHECK(parsed("fit=cover, N") == parsed("fit=cover,n"));
    CHECK(parsed("fit=none, sE ") == parsed("fit=none,se"));
    ImageSpec spec;
    CHECK(spec.parse("format=atari-gr9;size=80 220") == IMAGE_ERROR::UNSUPPORTED);
    CHECK(spec.parse("size=8\x9b"
                     "0,220") == IMAGE_ERROR::UNSUPPORTED);
}

TEST_CASE("a failed parse leaves the spec as it was")
{
    ImageSpec spec = parsed("format=atari-gr9;size=80,220;fit=contain;header");
    const ImageSpec before = spec;
    for (const char *bad :
         {"bogus", "palette=atari", "fit=1", "format=atari-gr8;bg=1", "size=0,5",
          "pixel=2,2;palette=atari;colors=20", "header;palette=mono;bg=7"})
    {
        CAPTURE(bad);
        CHECK(spec.parse(bad) != IMAGE_ERROR::NONE);
        CHECK(spec == before);
    }
    CHECK(spec.parse("format=atari-gr8") == IMAGE_ERROR::NONE);
    CHECK(spec != before);
}

TEST_CASE("a spec owns its colors")
{
    ImageSpec copy;
    {
        ImageSpec original = parsed("palette=102030,405060,708090");
        copy = original;
        CHECK(original.parse("palette=ffffff,000000") == IMAGE_ERROR::NONE);
    }
    const HardwarePalette &palette = copy.output().palette;
    REQUIRE(palette.count() == 3);
    CHECK(palette.rgb()[0] == 0x10);
    CHECK(palette.rgb()[8] == 0x90);
    ImageSpec moved = std::move(copy);
    CHECK(moved.output().palette.rgb()[3] == 0x40);
}

TEST_CASE("the order of settings does not matter, and a written setting beats the preset")
{
    const ImageSpec reference =
        parsed("format=atari-gr9;pixel=4,1;palette=atari-gray;size=80,220;fit=contain,nw");
    CHECK(parsed("fit=contain,nw;size=80,220;palette=atari-gray;pixel=4,1;format=atari-gr9") ==
          reference);
    CHECK(parsed("palette=atari-gray;size=80,220;format=atari-gr9;fit=contain,nw;pixel=4,1") ==
          reference);
    CHECK(parsed("size=80,220;pixel=4,1;palette=atari-gray;format=atari-gr9;fit=contain,nw") ==
          reference);
    CHECK(parsed("format=atari-gr9;fit=contain,nw;size=80,220") == reference);

    const ImageSpec swapped = parsed("format=atari-gr9;palette=mono;size=80,220;fit=contain");
    CHECK(parsed("palette=mono;fit=contain;size=80,220;format=atari-gr9") == swapped);
    CHECK(parsed("size=80,220;fit=contain;format=atari-gr9;palette=mono") == swapped);
    CHECK(swapped.output().palette.count() == 2);
    CHECK(swapped != reference);

    // the last of two equal settings wins
    CHECK(parsed("pixel=1,1;pixel=4,1;palette=mono;palette=atari-gray;format=atari-gr9;"
                 "size=1,1;size=80,220;fit=cover;fit=contain,nw") == reference);
    CHECK(parsed("format=atari-gr10;colors=4").output().colors == 4);
    CHECK(parsed("colors=4;format=atari-gr10").output().colors == 4);
    CHECK(parsed("format=atari-gr10;colors=2;colors=5").output().colors == 5);
}

namespace
{
Placement place(const char *text, int srcWidth, int srcHeight)
{
    ImageSpec spec = parsed(text);
    Placement placement;
    REQUIRE(spec.fit().place(srcWidth, srcHeight, placement) == IMAGE_ERROR::NONE);
    return placement;
}

void check_rect(const Rect &got, int left, int top, int right, int bottom)
{
    CHECK(got.left == left);
    CHECK(got.top == top);
    CHECK(got.right == right);
    CHECK(got.bottom == bottom);
}

// The nine anchors, as 0 for the start of an axis, 1 for the middle and 2 for the end.
struct AnchorCase
{
    const char *name;
    int horizontal;
    int vertical;
};

const AnchorCase kAnchorCases[] = {
    {"nw", 0, 0}, {"n", 1, 0},  {"ne", 2, 0}, {"w", 0, 1},  {"c", 1, 1},
    {"e", 2, 1},  {"sw", 0, 2}, {"s", 1, 2},  {"se", 2, 2},
};
} // namespace

TEST_CASE("fill stretches to the size whatever the picture")
{
    for (const char *spec : {"size=160,120;fit=fill", "size=160,120;fit=fill,se"})
    {
        CAPTURE(spec);
        for (const Placement &placement :
             {place(spec, 100, 900), place(spec, 900, 100), place(spec, 40, 30)})
        {
            CHECK(placement.width == 160);
            CHECK(placement.height == 120);
            check_rect(placement.dest, 0, 0, 160, 120);
            check_rect(placement.content, 0, 0, 160, 120);
        }
    }
}

TEST_CASE("contain fits the whole picture and leaves bars")
{
    Placement tall = place("size=160,120;fit=contain", 100, 900);
    CHECK(tall.width == 160);
    CHECK(tall.height == 120);
    check_rect(tall.dest, 73, 0, 87, 120);
    check_rect(tall.content, 73, 0, 87, 120);

    Placement wide = place("size=160,120;fit=contain", 900, 100);
    check_rect(wide.dest, 0, 51, 160, 69);
    check_rect(wide.content, 0, 51, 160, 69);

    // a small picture is enlarged
    check_rect(place("size=160,120;fit=contain", 40, 30).dest, 0, 0, 160, 120);
    check_rect(place("size=160,120;fit=contain", 20, 30).dest, 40, 0, 120, 120);
}

TEST_CASE("cover fills the size and cuts the overflow")
{
    Placement wide = place("size=160,120", 900, 100);
    CHECK(wide.width == 160);
    CHECK(wide.height == 120);
    check_rect(wide.dest, -460, 0, 620, 120);
    check_rect(wide.content, 0, 0, 160, 120);

    Placement tall = place("size=160,120;fit=cover", 100, 900);
    check_rect(tall.dest, 0, -660, 160, 780);
    check_rect(tall.content, 0, 0, 160, 120);

    // a small picture is enlarged
    check_rect(place("size=160,120", 40, 30).dest, 0, 0, 160, 120);
    check_rect(place("size=160,120", 20, 30).dest, 0, -60, 160, 180);
}

TEST_CASE("none puts one source pixel on each output row")
{
    Placement small = place("size=160,120;fit=none", 40, 30);
    CHECK(small.width == 160);
    CHECK(small.height == 120);
    check_rect(small.dest, 60, 45, 100, 75);
    check_rect(small.content, 60, 45, 100, 75);

    Placement wide = place("size=160,120;fit=none", 900, 100);
    check_rect(wide.dest, -370, 10, 530, 110);
    check_rect(wide.content, 0, 10, 160, 110);

    Placement tall = place("size=160,120;fit=none", 100, 900);
    check_rect(tall.dest, 30, -390, 130, 510);
    check_rect(tall.content, 30, 0, 130, 120);

    Placement huge = place("size=160,120;fit=none,nw", 900, 900);
    check_rect(huge.dest, 0, 0, 900, 900);
    check_rect(huge.content, 0, 0, 160, 120);
}

TEST_CASE("shrink is none for a small picture and contain for a large one")
{
    for (const char *text :
         {"size=160,120", "size=80,120;pixel=4,1", "size=300,200;pixel=2,1"})
    {
        CAPTURE(text);
        const std::string none = std::string(text) + ";fit=none";
        const std::string shrink = std::string(text) + ";fit=shrink";
        const std::string contain = std::string(text) + ";fit=contain";
        for (const auto &[srcWidth, srcHeight] :
             {std::pair{40, 30}, std::pair{20, 3}, std::pair{3, 20}})
        {
            CAPTURE(srcWidth);
            CAPTURE(srcHeight);
            Placement placement = place(shrink.c_str(), srcWidth, srcHeight);
            Placement reference = place(none.c_str(), srcWidth, srcHeight);
            check_rect(placement.dest, reference.dest.left, reference.dest.top,
                       reference.dest.right, reference.dest.bottom);
        }
        for (const auto &[srcWidth, srcHeight] :
             {std::pair{900, 100}, std::pair{100, 900}, std::pair{1000, 1000}})
        {
            CAPTURE(srcWidth);
            CAPTURE(srcHeight);
            Placement placement = place(shrink.c_str(), srcWidth, srcHeight);
            Placement reference = place(contain.c_str(), srcWidth, srcHeight);
            check_rect(placement.dest, reference.dest.left, reference.dest.top,
                       reference.dest.right, reference.dest.bottom);
        }
    }
    check_rect(place("size=160,120;fit=shrink", 40, 30).dest, 60, 45, 100, 75);
    check_rect(place("size=160,120;fit=shrink", 900, 100).dest, 0, 51, 160, 69);
    // wide enough to need shrinking, but not tall enough
    check_rect(place("size=160,120;fit=shrink", 200, 100).dest, 0, 20, 160, 100);
}

TEST_CASE("a pixel that is not square changes the logical size")
{
    // 80 pixels of 4 by 1 are as wide as 320 pixels of 1 by 1
    Placement wide = place("pixel=4,1;size=80,220;fit=contain", 100, 100);
    CHECK(wide.width == 80);
    CHECK(wide.height == 220);
    check_rect(wide.dest, 13, 0, 68, 220);

    check_rect(place("format=atari-gr9;size=80,220;fit=contain", 320, 220).dest, 0, 0, 80,
               220);

    const char *const base = "pixel=4,1;size=80,120;";
    check_rect(place((std::string(base) + "fit=fill").c_str(), 100, 100).dest, 0, 0, 80, 120);
    check_rect(place((std::string(base) + "fit=contain").c_str(), 100, 100).dest, 25, 0, 55,
               120);
    check_rect(place((std::string(base) + "fit=cover").c_str(), 100, 100).dest, 0, -100, 80,
               220);
    check_rect(place((std::string(base) + "fit=none").c_str(), 100, 100).dest, 28, 10, 53,
               110);
    check_rect(place((std::string(base) + "fit=shrink").c_str(), 100, 100).dest, 28, 10, 53,
               110);

    // a pixel taller than wide doubles the columns that hold a source pixel each
    check_rect(place("pixel=1,2;size=200,100;fit=none", 40, 30).dest, 60, 35, 140, 65);
}

TEST_CASE("every anchor keeps the part of the picture it names when the overflow is cut")
{
    for (const AnchorCase &item : kAnchorCases)
    {
        CAPTURE(item.name);
        const std::string text = std::string("size=160,120;fit=cover,") + item.name;
        // 200 x 100 overflows by 80 columns; 100 x 200 by 200 rows
        const int kLeft[] = {0, -40, -80};
        const int kTop[] = {0, -100, -200};
        Placement wide = place(text.c_str(), 200, 100);
        check_rect(wide.dest, kLeft[item.horizontal], 0, kLeft[item.horizontal] + 240, 120);
        check_rect(wide.content, 0, 0, 160, 120);
        Placement tall = place(text.c_str(), 100, 200);
        check_rect(tall.dest, 0, kTop[item.vertical], 160, kTop[item.vertical] + 320);
        check_rect(tall.content, 0, 0, 160, 120);
    }
}

TEST_CASE("every anchor puts a picture that leaves bars where it names")
{
    for (const AnchorCase &item : kAnchorCases)
    {
        CAPTURE(item.name);
        const std::string text = std::string("size=160,120;fit=contain,") + item.name;
        // 200 x 100 leaves 40 rows; 100 x 200 leaves 100 columns
        const int kTop[] = {0, 20, 40};
        const int kLeft[] = {0, 50, 100};
        Placement wide = place(text.c_str(), 200, 100);
        check_rect(wide.dest, 0, kTop[item.vertical], 160, kTop[item.vertical] + 80);
        check_rect(wide.content, 0, kTop[item.vertical], 160, kTop[item.vertical] + 80);
        Placement tall = place(text.c_str(), 100, 200);
        check_rect(tall.dest, kLeft[item.horizontal], 0, kLeft[item.horizontal] + 60, 120);
        check_rect(tall.content, kLeft[item.horizontal], 0, kLeft[item.horizontal] + 60, 120);
    }
}

TEST_CASE("every anchor places an unscaled picture, small or large")
{
    for (const AnchorCase &item : kAnchorCases)
    {
        CAPTURE(item.name);
        const std::string none = std::string("size=160,120;fit=none,") + item.name;
        const std::string shrink = std::string("size=160,120;fit=shrink,") + item.name;
        // 40 x 30 leaves 120 columns and 90 rows
        const int kLeft[] = {0, 60, 120};
        const int kTop[] = {0, 45, 90};
        for (const std::string &text : {none, shrink})
        {
            Placement small = place(text.c_str(), 40, 30);
            check_rect(small.dest, kLeft[item.horizontal], kTop[item.vertical],
                       kLeft[item.horizontal] + 40, kTop[item.vertical] + 30);
            check_rect(small.content, small.dest.left, small.dest.top, small.dest.right,
                       small.dest.bottom);
        }
        // 300 x 200 overflows by 140 columns and 80 rows
        const int kBigLeft[] = {0, -70, -140};
        const int kBigTop[] = {0, -40, -80};
        Placement big = place(none.c_str(), 300, 200);
        check_rect(big.dest, kBigLeft[item.horizontal], kBigTop[item.vertical],
                   kBigLeft[item.horizontal] + 300, kBigTop[item.vertical] + 200);
        check_rect(big.content, 0, 0, 160, 120);
    }
}

TEST_CASE("a size with a side left out follows the aspect of the picture")
{
    Placement byWidth = place("size=80", 100, 50);
    CHECK(byWidth.width == 80);
    CHECK(byWidth.height == 40);
    check_rect(byWidth.dest, 0, 0, 80, 40);
    check_rect(byWidth.content, 0, 0, 80, 40);

    Placement byHeight = place("size=,100", 100, 50);
    CHECK(byHeight.width == 200);
    CHECK(byHeight.height == 100);
    check_rect(byHeight.dest, 0, 0, 200, 100);

    CHECK(place("size=80,", 100, 50).height == 40);
    CHECK(place("size=,10", 100, 80).width == 13);
    CHECK(place("size=,10", 100, 80).height == 10);
    CHECK(place("size=1", 1000, 10).height == 1);
    CHECK(place("size=,1", 10, 1000).width == 1);

    // the logical size counts the shape of the output pixel
    Placement wide = place("pixel=2,1;size=100", 400, 100);
    CHECK(wide.width == 100);
    CHECK(wide.height == 50);
    Placement high = place("pixel=2,1;size=,50", 400, 100);
    CHECK(high.width == 100);
    CHECK(high.height == 50);
    Placement preset = place("format=atari-gr9;size=80", 320, 220);
    CHECK(preset.width == 80);
    CHECK(preset.height == 220);

    // the missing side is the same whatever the mode
    for (const char *mode : {"fill", "cover", "contain", "none", "shrink"})
    {
        CAPTURE(mode);
        const std::string text = std::string("size=80;fit=") + mode;
        CHECK(place(text.c_str(), 100, 50).height == 40);
    }
}

TEST_CASE("a side that follows the picture may come out too large")
{
    Placement placement;
    CHECK(parsed("size=2048").fit().place(1, 4, placement) == IMAGE_ERROR::TOO_LARGE);
    CHECK(parsed("size=,2048").fit().place(4, 1, placement) == IMAGE_ERROR::TOO_LARGE);
    CHECK(parsed("size=1000").fit().place(1, 4, placement) == IMAGE_ERROR::TOO_LARGE);
    CHECK(parsed("size=512").fit().place(1, 4, placement) == IMAGE_ERROR::NONE);
    CHECK(placement.height == 2048);
    CHECK(parsed("size=2048,2048").fit().place(1, 4, placement) == IMAGE_ERROR::NONE);
    CHECK(parsed("size=2048,2048").fit().place(0, 4, placement) == IMAGE_ERROR::CORRUPT);
    CHECK(convert_bytes(noise_png(1, 4), "size=2048").error == IMAGE_ERROR::TOO_LARGE);
    CHECK(convert_bytes(noise_png(4, 1), "size=,2048").error == IMAGE_ERROR::TOO_LARGE);
    CHECK(convert_bytes(noise_png(1, 4), "size=2048,2048").error == IMAGE_ERROR::NONE);
}

TEST_CASE("an enlarged axis that would overflow 32 bits is too large")
{
    std::vector<uint8_t> wide = make_png(30000, 1, std::vector<uint8_t>(30000 * 3, 0x80));
    CHECK(convert_bytes(wide, "size=2048,2").error == IMAGE_ERROR::TOO_LARGE);
    CHECK(convert_bytes(wide, "size=1024,1").error == IMAGE_ERROR::NONE);
    CHECK(convert_bytes(wide, "size=100,2;fit=contain").error == IMAGE_ERROR::NONE);
}

TEST_CASE("an unscaled picture is drawn where its anchor puts it, with black elsewhere")
{
    const std::vector<uint8_t> white = make_png(4, 4, std::vector<uint8_t>(4 * 4 * 3, 0xFF));
    const char *const common = "size=8,8;dither=none;contrast=off;fit=";
    Result corner = convert_bytes(white, (std::string(common) + "none,nw").c_str());
    REQUIRE(corner.error == IMAGE_ERROR::NONE);
    REQUIRE(corner.packet.size() == 8);
    for (int row = 0; row < 8; row++)
        CHECK(corner.packet[row] == (row < 4 ? 0xF0 : 0x00));

    Result opposite = convert_bytes(white, (std::string(common) + "shrink,se").c_str());
    REQUIRE(opposite.error == IMAGE_ERROR::NONE);
    for (int row = 0; row < 8; row++)
        CHECK(opposite.packet[row] == (row < 4 ? 0x00 : 0x0F));

    Result middle = convert_bytes(white, (std::string(common) + "none").c_str());
    REQUIRE(middle.error == IMAGE_ERROR::NONE);
    for (int row = 0; row < 8; row++)
        CHECK(middle.packet[row] == (row >= 2 && row < 6 ? 0x3C : 0x00));
}

TEST_CASE("an unscaled picture is decoded at its own size, or less")
{
    for (const char *text : {"size=40,24;fit=none,nw", "size=40,24;fit=shrink,nw"})
    {
        CAPTURE(text);
        ImageSpec spec = parsed(text);
        Canvas canvas;
        Resampler resampler(canvas, spec.fit(), CANVAS_KIND::GRAY);
        int destWidth = 0, destHeight = 0;
        REQUIRE(resampler.plan(333, 197, &destWidth, &destHeight) == IMAGE_ERROR::NONE);
        CHECK(canvas.width() == 40);
        CHECK(canvas.height() == 24);
        check_rect(resampler.content(), 0, 0, 40, 24);
        if (spec.fit().choice.mode == FIT_MODE::NONE)
        {
            CHECK(destWidth == 333);
            CHECK(destHeight == 197);
            check_rect(resampler.destRect(), 0, 0, 333, 197);
        }
        else
        {
            CHECK(destWidth == 40);
            CHECK(destHeight == 24);
        }
    }

    // shrink never asks for more than the picture has
    ImageSpec spec = parsed("size=640,480;fit=shrink");
    Canvas canvas;
    Resampler resampler(canvas, spec.fit(), CANVAS_KIND::GRAY);
    int destWidth = 0, destHeight = 0;
    REQUIRE(resampler.plan(333, 197, &destWidth, &destHeight) == IMAGE_ERROR::NONE);
    CHECK(destWidth == 333);
    CHECK(destHeight == 197);
    check_rect(resampler.content(), 154, 142, 487, 339);

    // With no scaling the window is the picture's own pixels, so with no dither it is the same
    // bits as the whole picture.
    std::vector<uint8_t> jpeg = read_corpus("jpeg_odd_333x197.jpg");
    Result whole = convert_bytes(jpeg, "size=333,197;dither=none;contrast=off");
    Result window = convert_bytes(jpeg, "size=40,24;fit=none,nw;dither=none;contrast=off");
    REQUIRE(whole.error == IMAGE_ERROR::NONE);
    REQUIRE(window.error == IMAGE_ERROR::NONE);
    std::vector<uint8_t> wholeBits = unpack(whole.packet.data(), 333, 197, 1);
    std::vector<uint8_t> windowBits = unpack(window.packet.data(), 40, 24, 1);
    for (int posY = 0; posY < 24; posY++)
        for (int posX = 0; posX < 40; posX++)
            CHECK(windowBits[posY * 40 + posX] == wholeBits[posY * 333 + posX]);
}

namespace {

struct EXIFEntry
{
    uint16_t tag;
    uint16_t type;
    uint32_t count;
    uint16_t value;
};

struct EXIFShape
{
    uint32_t directory = 8;
    size_t cut = 0; // bytes left off the end
};

template <typename Field>
void append_field(std::vector<uint8_t> &bytes, uint32_t value)
{
    Field field;
    field = value;
    bytes.insert(bytes.end(), field.bytes, field.bytes + sizeof(field));
}

// The JPEG with an EXIF segment put after its SOI.
template <typename Short = u16le_t, typename Long = u32le_t>
std::vector<uint8_t> with_exif(const std::vector<uint8_t> &jpeg,
                               const std::vector<EXIFEntry> &entries,
                               const EXIFShape &shape = {})
{
    std::vector<uint8_t> body = {'E', 'x', 'i', 'f', 0, 0};
    body.insert(body.end(), 2, std::is_same_v<Short, u16be_t> ? 'M' : 'I');
    append_field<Short>(body, 42);
    append_field<Long>(body, shape.directory);
    for (uint32_t pos = 8; pos < shape.directory && pos < 64; pos++)
        body.push_back(0xFF);
    append_field<Short>(body, entries.size());
    for (const EXIFEntry &entry : entries)
    {
        append_field<Short>(body, entry.tag);
        append_field<Short>(body, entry.type);
        append_field<Long>(body, entry.count);
        append_field<Short>(body, entry.value);
        append_field<Short>(body, 0);
    }
    append_field<Long>(body, 0);
    body.resize(body.size() - shape.cut);
    std::vector<uint8_t> out(jpeg.begin(), jpeg.begin() + 2);
    out.insert(out.end(), {0xFF, 0xE1});
    append_field<u16be_t>(out, body.size() + 2);
    out.insert(out.end(), body.begin(), body.end());
    out.insert(out.end(), jpeg.begin() + 2, jpeg.end());
    return out;
}

template <typename Short = u16le_t, typename Long = u32le_t>
std::vector<uint8_t> with_orientation(const std::vector<uint8_t> &jpeg, uint16_t value)
{
    return with_exif<Short, Long>(
        jpeg, {{0x010F, 2, 4, 0x4141}, {0x0112, 3, 1, value}, {0x0128, 3, 1, 2}});
}

// A 16 level packet as one level per pixel.
std::vector<uint8_t> levels_of(const Result &result, int width, int height)
{
    REQUIRE(result.error == IMAGE_ERROR::NONE);
    const size_t rowBytes = (width + 1) / 2;
    REQUIRE(result.packet.size() == rowBytes * height);
    std::vector<uint8_t> levels;
    for (int row = 0; row < height; row++)
        for (int col = 0; col < width; col++)
            levels.push_back(result.packet[row * rowBytes + col / 2] >> (col % 2 ? 0 : 4) &
                             15);
    return levels;
}

// Where the EXIF standard puts the pixel of the stored picture that is seen at an upright
// place.
size_t stored_index(int value, int col, int row, int width, int height)
{
    const int storedW = value >= 5 ? height : width, storedH = value >= 5 ? width : height;
    const int right = storedW - 1, bottom = storedH - 1;
    const int places[8][2] = {
        {col, row}, {right - col, row},  {right - col, bottom - row}, {col, bottom - row},
        {row, col}, {row, bottom - col}, {right - row, bottom - col}, {right - row, col}};
    return static_cast<size_t>(places[value - 1][1]) * storedW + places[value - 1][0];
}
} // namespace

TEST_CASE("a JPEG comes out upright whatever its EXIF orientation")
{
    // one per decoder: TJpgDec, the reduced decoder, and one enlarged
    for (const char *name : {"jpeg_odd_333x197.jpg", "base_gray_odd_333x197.jpg",
                             "prog_tiny_64x48.jpg", "jpeg_tiny_64x48.jpg"})
    {
        const std::vector<uint8_t> jpeg = read_corpus(name);
        for (int value = 1; value <= 8; value++)
        {
            const std::vector<uint8_t> exif =
                value % 2 ? with_orientation<u16be_t, u32be_t>(jpeg, value)
                          : with_orientation(jpeg, value);
            for (const char *fit : {"fill", "contain", "cover"})
            {
                CAPTURE(name);
                CAPTURE(value);
                CAPTURE(fit);
                const int width = 90, height = 70;
                const bool side = value >= 5;
                const std::string rest =
                    std::string(";palette=atari-gray;dither=none;contrast=off;fit=") + fit;
                const std::string upright = "size=90,70" + rest;
                const std::string stored = (side ? "size=70,90" : "size=90,70") + rest;
                const std::vector<uint8_t> plain =
                    levels_of(convert_bytes(jpeg, stored.c_str()), side ? height : width,
                              side ? width : height);
                const std::vector<uint8_t> turned =
                    levels_of(convert_bytes(exif, upright.c_str()), width, height);
                int wrong = 0;
                for (int row = 0; row < height; row++)
                    for (int col = 0; col < width; col++)
                        wrong += turned[row * width + col] !=
                                 plain[stored_index(value, col, row, width, height)];
                CHECK(wrong == 0);
            }
        }
    }
}

TEST_CASE("size, anchor and color work on the upright picture")
{
    const std::vector<uint8_t> jpeg = read_corpus("jpeg_odd_333x197.jpg");
    const std::vector<uint8_t> turned = with_orientation(jpeg, 6);
    // the side left out follows 197 x 333, not 333 x 197
    CHECK(convert_bytes(turned, "size=80,;palette=atari-gray").packet.size() == 40u * 135);
    // the upright top is the stored left, and the upright left the stored bottom
    const char *rest = ";palette=atari-gray;dither=none;contrast=off";
    const auto upright = levels_of(
        convert_bytes(turned, (std::string("size=90,70;fit=contain,nw") + rest).c_str()), 90,
        70);
    const auto plain = levels_of(
        convert_bytes(jpeg, (std::string("size=70,90;fit=contain,sw") + rest).c_str()), 70,
        90);
    int wrong = 0;
    for (int row = 0; row < 70; row++)
        for (int col = 0; col < 90; col++)
            wrong += upright[row * 90 + col] != plain[stored_index(6, col, row, 90, 70)];
    CHECK(wrong == 0);
    // three bytes a pixel, through the resampler alone
    for (int value = 1; value <= 8; value++)
    {
        CAPTURE(value);
        const PictureFit fit = parsed("size=3,2;fit=fill").fit();
        const int srcW = value >= 5 ? 2 : 3, srcH = value >= 5 ? 3 : 2;
        Canvas canvas;
        Resampler resampler(canvas, fit, CANVAS_KIND::RGB);
        resampler.orient(Orientation::fromEXIF(value));
        int dstW, dstH;
        REQUIRE(resampler.plan(srcW, srcH, &dstW, &dstH) == IMAGE_ERROR::NONE);
        CHECK(dstW == srcW);
        CHECK(dstH == srcH);
        REQUIRE(resampler.begin(srcW, srcH) == IMAGE_ERROR::NONE);
        for (int row = 0; row < srcH; row++)
        {
            std::vector<uint8_t> rgb;
            for (int idx = 0; idx < srcW * 3; idx++)
                rgb.push_back(static_cast<uint8_t>(row * srcW * 3 + idx));
            REQUIRE(resampler.row(row, rgb.data()) == IMAGE_ERROR::NONE);
        }
        REQUIRE(resampler.end() == IMAGE_ERROR::NONE);
        for (int row = 0; row < 2; row++)
            for (int idx = 0; idx < 9; idx++)
                CHECK(canvas.row(row)[idx] ==
                      stored_index(value, idx / 3, row, 3, 2) * 3 + idx % 3);
    }
}

TEST_CASE("an EXIF segment with no good orientation changes nothing")
{
    const std::vector<uint8_t> jpeg = read_corpus("jpeg_odd_333x197.jpg");
    const std::vector<uint8_t> plain = convert_bytes(jpeg).packet;
    auto same = [&](const std::vector<uint8_t> &bytes) {
        return convert_bytes(bytes).packet == plain;
    };
    CHECK_FALSE(same(with_orientation(jpeg, 6)));
    for (uint16_t value : {0, 1, 9, 0x0600, 0xFFFF})
        CHECK(same(with_orientation(jpeg, value)));
    CHECK(same(with_exif(jpeg, {})));
    CHECK(same(with_exif(jpeg, {{0x0112, 4, 1, 6}}))); // the wrong type
    CHECK(same(with_exif(jpeg, {{0x0112, 3, 2, 6}}))); // two values
    EXIFShape shape;
    shape.directory = 30; // a directory further on is found
    CHECK_FALSE(same(with_exif(jpeg, {{0x0112, 3, 1, 6}}, shape)));
    for (uint32_t directory : {0u, 7u, 5000u, 0xFFFFFFFFu})
    {
        shape.directory = directory;
        CHECK(same(with_exif(jpeg, {{0x0112, 3, 1, 6}}, shape)));
    }
    shape.directory = 8;
    for (shape.cut = 5; shape.cut <= 32; shape.cut++) // cut anywhere in the entry or before it
        CHECK(same(with_exif(jpeg, {{0x0112, 3, 1, 6}}, shape)));
    // a second APP1, as XMP is, leaves the first one's answer
    std::vector<uint8_t> two = with_orientation(jpeg, 6);
    const uint8_t xmp[] = {0xFF, 0xE1, 0, 8, 'h', 't', 't', 'p', ':', '/'};
    const auto *segment = reinterpret_cast<const SegmentLength *>(&two[4]);
    const size_t end = 4 + segment->length;
    two.insert(two.begin() + end, xmp, xmp + sizeof(xmp));
    CHECK(convert_bytes(two).packet == convert_bytes(with_orientation(jpeg, 6)).packet);
    // the stream ends inside the segment
    two.resize(20);
    CHECK(convert_bytes(two).error == IMAGE_ERROR::TRUNCATED);
}

TEST_CASE("bad input gives the matching error")
{
    CHECK(convert_file("bad_unknown.bin", "format=atari-gr8").error ==
          IMAGE_ERROR::NOT_AN_IMAGE);
    CHECK(convert_file("bad_png_truncated.png", "format=atari-gr8").error ==
          IMAGE_ERROR::TRUNCATED);
    CHECK(convert_file("bad_gif_truncated.gif", "format=atari-gr9").error ==
          IMAGE_ERROR::TRUNCATED);
    CHECK(convert_file("bad_jpeg_arith_sof9.jpg", "format=atari-gr10").error ==
          IMAGE_ERROR::UNSUPPORTED);
    CHECK(convert_bytes({}, "format=atari-gr8").error == IMAGE_ERROR::NOT_AN_IMAGE);
    CHECK(convert_file("png_tiny_64x48.png", "bogus").error == IMAGE_ERROR::UNSUPPORTED);
}

TEST_CASE("a JPEG that ends after every row is still a picture")
{
    Result result = convert_file("trunc_prog_in_dc.jpg", "format=atari-gr9");
    CHECK(result.error == IMAGE_ERROR::NONE);
    CHECK(result.packet.size() == 7680);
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

TEST_CASE("gr15 is four colors chosen from the Atari palette, darkest first")
{
    std::vector<uint8_t> bytes = read_corpus("jpeg_odd_333x197.jpg");
    Result plain = convert_bytes(bytes, "format=atari-gr15");
    REQUIRE(plain.error == IMAGE_ERROR::NONE);
    REQUIRE(plain.packet.size() == 4 + 7680);
    for (int idx = 0; idx < 4; idx++)
    {
        CAPTURE(idx);
        CHECK(plain.packet[idx] % 2 == 0);
        if (idx > 0)
            CHECK(luma_of(&kAtariRGB[plain.packet[idx] * 3]) >=
                  luma_of(&kAtariRGB[plain.packet[idx - 1] * 3]));
    }
    CHECK(convert_bytes(bytes, "format=atari-gr15").packet == plain.packet);
    CHECK(convert_bytes(bytes, "format=atari-gr15;size=160,192;fit=contain").packet !=
          plain.packet);
    CHECK(convert_bytes(bytes, "format=atari-gr15;contrast=off").packet != plain.packet);
}

TEST_CASE("a letterboxed gr10 picture keeps black for the bars")
{
    Result result =
        convert_file("png_tiny_64x48.png", "format=atari-gr10;size=80,192;fit=contain");
    REQUIRE(result.error == IMAGE_ERROR::NONE);
    CHECK(result.packet[0] == 0);
    CHECK((result.packet[9] >> 4) == 0);
}

TEST_CASE("a picture too thin to cover a pixel still gives a gr10 screen")
{
    Result result = convert_bytes(thin_png(), "format=atari-gr10;size=80,220;fit=contain");
    CHECK(result.error == IMAGE_ERROR::NONE);
}

TEST_CASE("the thumbnail preset is its written-out form")
{
    const ImageSpec preset = parsed("format=atari-thumb");
    const ImageSpec written =
        parsed("pixel=8,5;palette=atari;colors=5;planes=1;dither=none;size=5,8");
    CHECK(preset == written);
    for (const char *name : {"jpeg_tiny_64x48.jpg", "png_tiny_64x48.png", "gif_global.gif"})
    {
        CAPTURE(name);
        CHECK(convert_file(name, "format=atari-thumb").packet ==
              convert_file(name,
                           "pixel=8,5;palette=atari;colors=5;planes=1;dither=none;size=5,8")
                  .packet);
    }
}

TEST_CASE("a chosen Atari palette holds only even registers")
{
    for (const char *name : {"jpeg_tiny_64x48.jpg", "png_tiny_64x48.png", "gif_global.gif",
                             "jpeg_odd_333x197.jpg"})
    {
        CAPTURE(name);
        Result nine = convert_file(name, "format=atari-gr10");
        REQUIRE(nine.error == IMAGE_ERROR::NONE);
        for (int idx = 0; idx < 9; idx++)
            CHECK(nine.packet[idx] % 2 == 0);
        Result thumb = convert_file(name, "format=atari-thumb");
        REQUIRE(thumb.error == IMAGE_ERROR::NONE);
        for (int idx = 0; idx < 5; idx++)
            CHECK(thumb.packet[idx] % 2 == 0);
        Result grays =
            convert_file(name, "palette=atari-gray;colors=4;size=40,20;fit=contain");
        REQUIRE(grays.error == IMAGE_ERROR::NONE);
        for (int idx = 0; idx < 4; idx++)
        {
            CHECK(grays.packet[idx] < 16);
            CHECK(grays.packet[idx] % 2 == 0);
        }
    }
}

TEST_CASE("the background is entry 0 or has no entry, and is never chosen")
{
    for (const char *name : {"jpeg_tiny_64x48.jpg", "png_tiny_64x48.png", "gif_global.gif",
                             "jpeg_odd_333x197.jpg"})
    {
        CAPTURE(name);
        for (int bg : {0, 2, 148, 149})
        {
            CAPTURE(bg);
            const std::string packed =
                "palette=atari;colors=6;size=40,24;fit=contain;bg=" + std::to_string(bg);
            Result result = convert_file(name, packed.c_str());
            REQUIRE(result.error == IMAGE_ERROR::NONE);
            REQUIRE(result.packet.size() == 6 + 40 * 4 / 8 * 24);
            CHECK(result.packet[0] == bg);
            for (int idx = 1; idx < 6; idx++)
            {
                CHECK(result.packet[idx] != bg - bg % 2);
                CHECK(result.packet[idx] != bg);
            }

            const std::string planes =
                "palette=atari;colors=5;planes=1;size=40,24;fit=contain;bg=" +
                std::to_string(bg);
            Result layers = convert_file(name, planes.c_str());
            REQUIRE(layers.error == IMAGE_ERROR::NONE);
            REQUIRE(layers.packet.size() == 5 + 5 * (40 / 8) * 24);
            for (int idx = 0; idx < 5; idx++)
                CHECK(layers.packet[idx] != bg - bg % 2);
        }
    }
}

TEST_CASE("planes never overlap and each pixel is in the plane of its nearest color")
{
    const std::vector<uint8_t> colors = {0, 0, 0, 255, 0,   0,   0, 255,
                                         0, 0, 0, 255, 255, 255, 0};
    const std::vector<uint8_t> rgb = noise_rgb(16, 16);
    const std::vector<uint8_t> bytes = make_png(16, 16, rgb);
    const char *list = "palette=000000,ff0000,00ff00,0000ff,ffff00;dither=none;contrast=off;"
                       "size=16,16;fit=contain";

    // packed: the value is the index of the nearest color
    Result packed = convert_bytes(bytes, list);
    REQUIRE(packed.error == IMAGE_ERROR::NONE);
    std::vector<uint8_t> values = unpack(packed.packet.data(), 16, 16, 4);
    for (int pixel = 0; pixel < 256; pixel++)
        CHECK(values[pixel] == nearest_color(&rgb[pixel * 3], colors));

    for (int bg : {0, 2, 4})
    {
        CAPTURE(bg);
        const std::string text = std::string(list) + ";planes=1;bg=" + std::to_string(bg);
        Result layers = convert_bytes(bytes, text.c_str());
        REQUIRE(layers.error == IMAGE_ERROR::NONE);
        REQUIRE(layers.packet.size() == 4 * 2 * 16);

        // the displayed colors, background first
        std::vector<uint8_t> shown(colors.begin() + bg * 3, colors.begin() + bg * 3 + 3);
        for (int idx = 0; idx < 5; idx++)
            if (idx != bg)
                shown.insert(shown.end(), colors.begin() + idx * 3,
                             colors.begin() + idx * 3 + 3);
        for (int posY = 0; posY < 16; posY++)
            for (int posX = 0; posX < 16; posX++)
            {
                const int nearest = nearest_color(&rgb[(posY * 16 + posX) * 3], shown);
                int inPlanes = 0;
                for (int plane = 0; plane < 4; plane++)
                {
                    const bool set =
                        (layers.packet[plane * 32 + posY * 2 + posX / 8] >> (7 - posX % 8)) &
                        1;
                    inPlanes += set ? 1 : 0;
                    CHECK(set == (nearest == plane + 1));
                }
                CHECK(inPlanes == (nearest == 0 ? 0 : 1));
            }
    }
}

TEST_CASE("without dither a gray pixel is the nearest gray")
{
    const std::vector<uint8_t> rgb = noise_rgb(16, 16);
    Result result = convert_bytes(
        make_png(16, 16, rgb),
        "palette=000000,555555,aaaaaa,ffffff;dither=none;contrast=off;size=16,16;fit=contain");
    REQUIRE(result.error == IMAGE_ERROR::NONE);
    const std::vector<uint8_t> values = unpack(result.packet.data(), 16, 16, 2);
    const int levels[4] = {0, 0x55, 0xAA, 0xFF};
    for (int pixel = 0; pixel < 256; pixel++)
    {
        const int gray = luma_of(&rgb[pixel * 3]);
        int best = 0;
        for (int idx = 1; idx < 4; idx++)
            if (abs(gray - levels[idx]) < abs(gray - levels[best]))
                best = idx;
        CHECK(values[pixel] == best);
    }
}

TEST_CASE("contrast stretches the levels and off leaves them")
{
    std::vector<uint8_t> rgb = noise_rgb(16, 16);
    for (uint8_t &byte : rgb)
        byte = static_cast<uint8_t>(100 + byte % 41);
    const std::vector<uint8_t> bytes = make_png(16, 16, rgb);
    CHECK(convert_bytes(bytes, "dither=none;size=16,16;fit=contain").packet !=
          convert_bytes(bytes, "dither=none;contrast=off;size=16,16;fit=contain").packet);
    CHECK(
        convert_bytes(bytes, "dither=none;palette=000000,ff0000,ffffff;size=16,16;fit=contain")
            .packet !=
        convert_bytes(
            bytes,
            "dither=none;palette=000000,ff0000,ffffff;contrast=off;size=16,16;fit=contain")
            .packet);
}

TEST_CASE("the header says what the packet holds")
{
    std::vector<uint8_t> bytes = read_corpus("jpeg_tiny_64x48.jpg");

    Result mono = convert_bytes(bytes, "header");
    REQUIRE(mono.error == IMAGE_ERROR::NONE);
    REQUIRE(mono.packet.size() == 8 + 2400);
    const uint8_t monoHeader[8] = {160, 0, 120, 0, 1, 0, 0, 0};
    CHECK(memcmp(mono.packet.data(), monoHeader, 8) == 0);

    Result chosen =
        convert_bytes(bytes, "header;palette=atari;colors=4;size=40,20;fit=contain");
    REQUIRE(chosen.error == IMAGE_ERROR::NONE);
    REQUIRE(chosen.packet.size() == 8 + 4 + 40 * 2 / 8 * 20);
    const uint8_t chosenHeader[8] = {40, 0, 20, 0, 2, 1, 4, 0};
    CHECK(memcmp(chosen.packet.data(), chosenHeader, 8) == 0);

    Result layers =
        convert_bytes(bytes, "header;palette=atari;colors=3;planes=1;size=16,8;fit=contain");
    REQUIRE(layers.error == IMAGE_ERROR::NONE);
    REQUIRE(layers.packet.size() == 8 + 3 + 3 * 2 * 8);
    const uint8_t layersHeader[8] = {16, 0, 8, 0, 1, 1, 3, 0};
    CHECK(memcmp(layers.packet.data(), layersHeader, 8) == 0);

    Result fixed = convert_bytes(bytes, "header;format=atari-gr9");
    REQUIRE(fixed.error == IMAGE_ERROR::NONE);
    const uint8_t fixedHeader[8] = {80, 0, 192, 0, 4, 0, 0, 0};
    CHECK(memcmp(fixed.packet.data(), fixedHeader, 8) == 0);
    CHECK(fixed.packet.size() == 8 + 7680);
}

TEST_CASE("cancelling stops the job")
{
    std::vector<uint8_t> bytes = read_corpus("jpeg_odd_333x197.jpg");
    for (size_t limit : {size_t(1), size_t(50), size_t(5000)})
    {
        CAPTURE(limit);
        std::atomic<bool> cancel{false};
        CancellingSource source(bytes, limit, cancel);
        ImageConversion job(source, parsed("format=atari-gr9"));
        CHECK(job.run(cancel) == IMAGE_ERROR::CANCELLED);
    }
    std::vector<uint8_t> prog = read_corpus("prog_tiny_64x48.jpg");
    std::atomic<bool> cancel{false};
    CancellingSource source(prog, 700, cancel);
    ImageConversion job(source, parsed("format=atari-gr10"));
    CHECK(job.run(cancel) == IMAGE_ERROR::CANCELLED);
}

TEST_CASE("a download over the cap is too large")
{
    EndlessSource source({0xFF, 0xD8, 0xFF, 0x00});
    ImageConversion job(source, parsed("format=atari-gr8"));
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
