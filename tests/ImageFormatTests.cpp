// lib/image: the presets of the platforms other than Atari, and atari-vbxe. The images in
// image_corpus/ are synthetic, generated for these tests. The golden CRCs assume
// -ffp-contract=off, and pin the packets so the ESP32 build can be held to them.
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include "Canvas.h"
#include "ImageConversion.h"
#include "ImageSpec.h"
#include "apple/AppleLoresPalette.h"
#include "coco/GIMEPalette.h"
#include "msdos/CGAPalette.h"
#include "tms9918/TMS9918Palette.h"
#include "v9938/V9938Palette.h"
#include "zxspectrum/ZXSpectrumPalette.h"
#include "c64/C64Palette.h"

#include <atomic>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <functional>
#include <string>
#include <vector>

namespace
{

constexpr size_t kApplePage = 8192;
constexpr size_t kCGAFrame = 16192;
constexpr size_t kCGABank = 8000;
constexpr size_t kCGAGap = 192;
constexpr size_t kCGABankStride = 8192;
constexpr size_t kTMS9918Table = 6144;
constexpr size_t kScreen5Pixels = 27136;
constexpr size_t kScreen8Frame = 54272;
constexpr size_t kZXSpectrumBitmap = 6144;
constexpr size_t kZXSpectrumFrame = 6912;
constexpr size_t kC64Bitmap = 8000;
constexpr size_t kC64Frame = 9000;
constexpr size_t kPaletteFrame = 768;

const char *const kImages[] = {"jpeg_odd_333x197.jpg", "png_pal4_trns.png",
                               "gif_transparent.gif"};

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

std::atomic<bool> g_neverCancel{false};

struct Result
{
    IMAGE_ERROR error = IMAGE_ERROR::NONE;
    std::vector<uint8_t> packet;
};

Result convert_file(const char *name, const std::string &text)
{
    Result result;
    const std::vector<uint8_t> bytes = read_corpus(name);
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

ImageSpec parsed(const std::string &text)
{
    ImageSpec spec;
    REQUIRE_MESSAGE(spec.parse(text) == IMAGE_ERROR::NONE, text);
    return spec;
}

IMAGE_ERROR parse_error(const std::string &text)
{
    ImageSpec spec;
    return spec.parse(text);
}

struct Golden
{
    const char *file;
    const char *spec;
    size_t length;
    uint32_t crc;
};

// Per preset, a JPEG, a PNG and a GIF: as is, contained, without contrast, without dither.
const Golden kGolden[] = {
    {"gif_transparent.gif", "format=apple2-hgr", 8192u, 0xa9889eaau},
    {"gif_transparent.gif", "format=apple2-hgr;fit=contain", 8192u, 0x40c878ebu},
    {"gif_transparent.gif", "format=apple2-hgr;contrast=off", 8192u, 0xb9c40fdcu},
    {"gif_transparent.gif", "format=apple2-hgr;dither=none", 8192u, 0x5c267d82u},
    {"jpeg_odd_333x197.jpg", "format=apple2-hgr", 8192u, 0x4f159eaeu},
    {"jpeg_odd_333x197.jpg", "format=apple2-hgr;fit=contain", 8192u, 0x776753a6u},
    {"jpeg_odd_333x197.jpg", "format=apple2-hgr;contrast=off", 8192u, 0x4f8fd3acu},
    {"jpeg_odd_333x197.jpg", "format=apple2-hgr;dither=none", 8192u, 0xd3e11b5au},
    {"png_pal4_trns.png", "format=apple2-hgr", 8192u, 0xc39a47eeu},
    {"png_pal4_trns.png", "format=apple2-hgr;fit=contain", 8192u, 0xb62e67b7u},
    {"png_pal4_trns.png", "format=apple2-hgr;contrast=off", 8192u, 0x58f252bau},
    {"png_pal4_trns.png", "format=apple2-hgr;dither=none", 8192u, 0xa4071f65u},
    {"gif_transparent.gif", "format=apple2-dhgr", 16384u, 0xbc4b8167u},
    {"gif_transparent.gif", "format=apple2-dhgr;fit=contain", 16384u, 0xcf2f1575u},
    {"gif_transparent.gif", "format=apple2-dhgr;contrast=off", 16384u, 0x7076d422u},
    {"gif_transparent.gif", "format=apple2-dhgr;dither=none", 16384u, 0xf3853300u},
    {"jpeg_odd_333x197.jpg", "format=apple2-dhgr", 16384u, 0x261b5ec6u},
    {"jpeg_odd_333x197.jpg", "format=apple2-dhgr;fit=contain", 16384u, 0xbcf8cd02u},
    {"jpeg_odd_333x197.jpg", "format=apple2-dhgr;contrast=off", 16384u, 0xd5f4a5efu},
    {"jpeg_odd_333x197.jpg", "format=apple2-dhgr;dither=none", 16384u, 0xf4ef1df1u},
    {"png_pal4_trns.png", "format=apple2-dhgr", 16384u, 0x50aeca59u},
    {"png_pal4_trns.png", "format=apple2-dhgr;fit=contain", 16384u, 0xee9ff07bu},
    {"png_pal4_trns.png", "format=apple2-dhgr;contrast=off", 16384u, 0xb29540eeu},
    {"png_pal4_trns.png", "format=apple2-dhgr;dither=none", 16384u, 0x6a4831beu},
    {"gif_transparent.gif", "format=apple2-dhgr-mono", 16384u, 0xa2095283u},
    {"gif_transparent.gif", "format=apple2-dhgr-mono;fit=contain", 16384u, 0x72afdf3au},
    {"gif_transparent.gif", "format=apple2-dhgr-mono;contrast=off", 16384u, 0x8abb2b9du},
    {"gif_transparent.gif", "format=apple2-dhgr-mono;dither=none", 16384u, 0x91e62e57u},
    {"jpeg_odd_333x197.jpg", "format=apple2-dhgr-mono", 16384u, 0xec067e03u},
    {"jpeg_odd_333x197.jpg", "format=apple2-dhgr-mono;fit=contain", 16384u, 0x85c3d6ceu},
    {"jpeg_odd_333x197.jpg", "format=apple2-dhgr-mono;contrast=off", 16384u, 0xe88e6276u},
    {"jpeg_odd_333x197.jpg", "format=apple2-dhgr-mono;dither=none", 16384u, 0x142bd9dau},
    {"png_pal4_trns.png", "format=apple2-dhgr-mono", 16384u, 0xf9b0647du},
    {"png_pal4_trns.png", "format=apple2-dhgr-mono;fit=contain", 16384u, 0x14e05db3u},
    {"png_pal4_trns.png", "format=apple2-dhgr-mono;contrast=off", 16384u, 0x9c5daf59u},
    {"png_pal4_trns.png", "format=apple2-dhgr-mono;dither=none", 16384u, 0x4bbc1ec3u},
    {"gif_transparent.gif", "format=adam-gr2", 12288u, 0xbdeba4f1u},
    {"gif_transparent.gif", "format=adam-gr2;fit=contain", 12288u, 0xa9c8265au},
    {"gif_transparent.gif", "format=adam-gr2;contrast=off", 12288u, 0xb715a623u},
    {"gif_transparent.gif", "format=adam-gr2;dither=none", 12288u, 0xb82eab27u},
    {"jpeg_odd_333x197.jpg", "format=adam-gr2", 12288u, 0xf1f4f447u},
    {"jpeg_odd_333x197.jpg", "format=adam-gr2;fit=contain", 12288u, 0x3226ae49u},
    {"jpeg_odd_333x197.jpg", "format=adam-gr2;contrast=off", 12288u, 0x37497890u},
    {"jpeg_odd_333x197.jpg", "format=adam-gr2;dither=none", 12288u, 0x6f70f689u},
    {"png_pal4_trns.png", "format=adam-gr2", 12288u, 0xf57260dbu},
    {"png_pal4_trns.png", "format=adam-gr2;fit=contain", 12288u, 0xfd752dd5u},
    {"png_pal4_trns.png", "format=adam-gr2;contrast=off", 12288u, 0xd67232edu},
    {"png_pal4_trns.png", "format=adam-gr2;dither=none", 12288u, 0x3127a174u},
    {"gif_transparent.gif", "format=coco-pmode4", 6144u, 0x00cd4907u},
    {"gif_transparent.gif", "format=coco-pmode4;fit=contain", 6144u, 0x1e813244u},
    {"gif_transparent.gif", "format=coco-pmode4;contrast=off", 6144u, 0x84cca3e5u},
    {"gif_transparent.gif", "format=coco-pmode4;dither=none", 6144u, 0x792ed98eu},
    {"jpeg_odd_333x197.jpg", "format=coco-pmode4", 6144u, 0xd78348c7u},
    {"jpeg_odd_333x197.jpg", "format=coco-pmode4;fit=contain", 6144u, 0x53b4c94cu},
    {"jpeg_odd_333x197.jpg", "format=coco-pmode4;contrast=off", 6144u, 0xc67c0597u},
    {"jpeg_odd_333x197.jpg", "format=coco-pmode4;dither=none", 6144u, 0x1987abb2u},
    {"png_pal4_trns.png", "format=coco-pmode4", 6144u, 0x412f67a8u},
    {"png_pal4_trns.png", "format=coco-pmode4;fit=contain", 6144u, 0xbcc63016u},
    {"png_pal4_trns.png", "format=coco-pmode4;contrast=off", 6144u, 0xf960bcb5u},
    {"png_pal4_trns.png", "format=coco-pmode4;dither=none", 6144u, 0x2ef32172u},
    {"gif_transparent.gif", "format=coco3-320", 32016u, 0x265f4876u},
    {"gif_transparent.gif", "format=coco3-320;fit=contain", 32016u, 0xaaa2e412u},
    {"gif_transparent.gif", "format=coco3-320;contrast=off", 32016u, 0x59f23efeu},
    {"gif_transparent.gif", "format=coco3-320;dither=none", 32016u, 0x0d957797u},
    {"jpeg_odd_333x197.jpg", "format=coco3-320", 32016u, 0xfa4741a5u},
    {"jpeg_odd_333x197.jpg", "format=coco3-320;fit=contain", 32016u, 0x2fbbe996u},
    {"jpeg_odd_333x197.jpg", "format=coco3-320;contrast=off", 32016u, 0x84f8efbdu},
    {"jpeg_odd_333x197.jpg", "format=coco3-320;dither=none", 32016u, 0xf69a106bu},
    {"png_pal4_trns.png", "format=coco3-320", 32016u, 0x62c999bau},
    {"png_pal4_trns.png", "format=coco3-320;fit=contain", 32016u, 0x072ed964u},
    {"png_pal4_trns.png", "format=coco3-320;contrast=off", 32016u, 0x75ec4019u},
    {"png_pal4_trns.png", "format=coco3-320;dither=none", 32016u, 0xc2e0882cu},
    {"gif_transparent.gif", "format=cga", 16193u, 0x543f934cu},
    {"gif_transparent.gif", "format=cga;fit=contain", 16193u, 0x1e9ace09u},
    {"gif_transparent.gif", "format=cga;contrast=off", 16193u, 0x6f5220e2u},
    {"gif_transparent.gif", "format=cga;dither=none", 16193u, 0xbfae4b54u},
    {"jpeg_odd_333x197.jpg", "format=cga", 16193u, 0x3b4ec0c2u},
    {"jpeg_odd_333x197.jpg", "format=cga;fit=contain", 16193u, 0xa22e38f9u},
    {"jpeg_odd_333x197.jpg", "format=cga;contrast=off", 16193u, 0x0a3104deu},
    {"jpeg_odd_333x197.jpg", "format=cga;dither=none", 16193u, 0x06c7e68cu},
    {"png_pal4_trns.png", "format=cga", 16193u, 0x9ba425b0u},
    {"png_pal4_trns.png", "format=cga;fit=contain", 16193u, 0x14c7928eu},
    {"png_pal4_trns.png", "format=cga;contrast=off", 16193u, 0xd77198d9u},
    {"png_pal4_trns.png", "format=cga;dither=none", 16193u, 0xf412ff45u},
    {"gif_transparent.gif", "format=cga-640", 16192u, 0x08fd5de7u},
    {"gif_transparent.gif", "format=cga-640;fit=contain", 16192u, 0x7cb45613u},
    {"gif_transparent.gif", "format=cga-640;contrast=off", 16192u, 0x9f55238du},
    {"gif_transparent.gif", "format=cga-640;dither=none", 16192u, 0x2c5b5496u},
    {"jpeg_odd_333x197.jpg", "format=cga-640", 16192u, 0x1a08bb93u},
    {"jpeg_odd_333x197.jpg", "format=cga-640;fit=contain", 16192u, 0xa5e3655fu},
    {"jpeg_odd_333x197.jpg", "format=cga-640;contrast=off", 16192u, 0xd450bcc3u},
    {"jpeg_odd_333x197.jpg", "format=cga-640;dither=none", 16192u, 0x40ebf6ceu},
    {"png_pal4_trns.png", "format=cga-640", 16192u, 0xb29e8527u},
    {"png_pal4_trns.png", "format=cga-640;fit=contain", 16192u, 0xa22f6400u},
    {"png_pal4_trns.png", "format=cga-640;contrast=off", 16192u, 0xdbee871au},
    {"png_pal4_trns.png", "format=cga-640;dither=none", 16192u, 0xb3b49cbbu},
    {"gif_transparent.gif", "format=vga", 64768u, 0x0f38b21eu},
    {"gif_transparent.gif", "format=vga;fit=contain", 64768u, 0x0f38b21eu},
    {"gif_transparent.gif", "format=vga;contrast=off", 64768u, 0xf05ed211u},
    {"gif_transparent.gif", "format=vga;dither=none", 64768u, 0xb75a4b8au},
    {"jpeg_odd_333x197.jpg", "format=vga", 64768u, 0x22a72c7au},
    {"jpeg_odd_333x197.jpg", "format=vga;fit=contain", 64768u, 0x33956445u},
    {"jpeg_odd_333x197.jpg", "format=vga;contrast=off", 64768u, 0xeb23e1f1u},
    {"jpeg_odd_333x197.jpg", "format=vga;dither=none", 64768u, 0x69799670u},
    {"png_pal4_trns.png", "format=vga", 64768u, 0x29337190u},
    {"png_pal4_trns.png", "format=vga;fit=contain", 64768u, 0x29337190u},
    {"png_pal4_trns.png", "format=vga;contrast=off", 64768u, 0x9d66cdd1u},
    {"png_pal4_trns.png", "format=vga;dither=none", 64768u, 0x406cff66u},
    {"gif_transparent.gif", "format=atari-vbxe", 62208u, 0x545fb777u},
    {"gif_transparent.gif", "format=atari-vbxe;fit=contain", 62208u, 0xd95ab2a9u},
    {"gif_transparent.gif", "format=atari-vbxe;contrast=off", 62208u, 0x9dd1cd08u},
    {"gif_transparent.gif", "format=atari-vbxe;dither=none", 62208u, 0x365658adu},
    {"jpeg_odd_333x197.jpg", "format=atari-vbxe", 62208u, 0x7039bef7u},
    {"jpeg_odd_333x197.jpg", "format=atari-vbxe;fit=contain", 62208u, 0xfc8b5e81u},
    {"jpeg_odd_333x197.jpg", "format=atari-vbxe;contrast=off", 62208u, 0xf13125f9u},
    {"jpeg_odd_333x197.jpg", "format=atari-vbxe;dither=none", 62208u, 0xe83fcb9au},
    {"png_pal4_trns.png", "format=atari-vbxe", 62208u, 0xa3bbf4f0u},
    {"png_pal4_trns.png", "format=atari-vbxe;fit=contain", 62208u, 0x6c7cffa7u},
    {"png_pal4_trns.png", "format=atari-vbxe;contrast=off", 62208u, 0x09f9f0bdu},
    {"png_pal4_trns.png", "format=atari-vbxe;dither=none", 62208u, 0x12ea861eu},
    {"gif_transparent.gif", "format=msx-sc5", 27168u, 0x23e4d164u},
    {"gif_transparent.gif", "format=msx-sc5;fit=contain", 27168u, 0xf7492c03u},
    {"gif_transparent.gif", "format=msx-sc5;contrast=off", 27168u, 0xf06cfe25u},
    {"gif_transparent.gif", "format=msx-sc5;dither=none", 27168u, 0xafec3e7fu},
    {"jpeg_odd_333x197.jpg", "format=msx-sc5", 27168u, 0xdbc09606u},
    {"jpeg_odd_333x197.jpg", "format=msx-sc5;fit=contain", 27168u, 0x8f431f3du},
    {"jpeg_odd_333x197.jpg", "format=msx-sc5;contrast=off", 27168u, 0x8916851bu},
    {"jpeg_odd_333x197.jpg", "format=msx-sc5;dither=none", 27168u, 0x6042b736u},
    {"png_pal4_trns.png", "format=msx-sc5", 27168u, 0x0ffca355u},
    {"png_pal4_trns.png", "format=msx-sc5;fit=contain", 27168u, 0x85738473u},
    {"png_pal4_trns.png", "format=msx-sc5;contrast=off", 27168u, 0x414464acu},
    {"png_pal4_trns.png", "format=msx-sc5;dither=none", 27168u, 0x452be2f6u},
    {"gif_transparent.gif", "format=msx-sc8", 54272u, 0x8835e19au},
    {"gif_transparent.gif", "format=msx-sc8;fit=contain", 54272u, 0xdadbcf00u},
    {"gif_transparent.gif", "format=msx-sc8;contrast=off", 54272u, 0xf216de2du},
    {"gif_transparent.gif", "format=msx-sc8;dither=none", 54272u, 0x1a9b9361u},
    {"jpeg_odd_333x197.jpg", "format=msx-sc8", 54272u, 0xa0ac7397u},
    {"jpeg_odd_333x197.jpg", "format=msx-sc8;fit=contain", 54272u, 0x2f628e2bu},
    {"jpeg_odd_333x197.jpg", "format=msx-sc8;contrast=off", 54272u, 0x6d5d8338u},
    {"jpeg_odd_333x197.jpg", "format=msx-sc8;dither=none", 54272u, 0x1b5c8c94u},
    {"png_pal4_trns.png", "format=msx-sc8", 54272u, 0x30a6c7a1u},
    {"png_pal4_trns.png", "format=msx-sc8;fit=contain", 54272u, 0x570f3c04u},
    {"png_pal4_trns.png", "format=msx-sc8;contrast=off", 54272u, 0xd074fc78u},
    {"png_pal4_trns.png", "format=msx-sc8;dither=none", 54272u, 0xb06bc677u},
};

// What each preset makes: its size, header and where its bytes go.
struct PresetInfo
{
    const char *name;
    int width;
    int height;
    int bitsPerPixel;
    int paletteEntryBytes;
    int paletteEntries;
    size_t pixelBytes;
    bool isLocked;
};

const PresetInfo kPresets[] = {
    {"atari-vbxe", 320, 192, 8, 3, 256, 61440, true},
    {"apple2-hgr", 280, 192, 1, 0, 0, kApplePage, true},
    {"apple2-dhgr", 140, 192, 4, 0, 0, 2 * kApplePage, true},
    {"apple2-dhgr-mono", 560, 192, 1, 0, 0, 2 * kApplePage, true},
    {"adam-gr2", 256, 192, 1, 0, 0, 2 * kTMS9918Table, true},
    {"msx-sc2", 256, 192, 1, 0, 0, 2 * kTMS9918Table, true},
    {"msx-sc5", 256, 212, 4, 2, 16, kScreen5Pixels, true},
    {"msx-sc8", 256, 212, 8, 0, 0, kScreen8Frame, true},
    {"coco-pmode4", 256, 192, 1, 0, 0, 6144, false},
    {"coco3-320", 320, 200, 4, 1, 16, 32000, false},
    {"zx-scr", 256, 192, 1, 0, 0, kZXSpectrumFrame, true},
    {"c64-hires", 320, 200, 1, 0, 0, kC64Frame, true},
    {"cga", 320, 200, 2, 1, 1, kCGAFrame, true},
    {"cga-640", 640, 200, 1, 0, 0, kCGAFrame, true},
    {"vga", 320, 200, 8, 3, 256, 64000, true},
};

size_t palette_bytes(const PresetInfo &info)
{ return static_cast<size_t>(info.paletteEntryBytes) * info.paletteEntries; }

std::string preset_spec(const PresetInfo &info, const std::string &more = "")
{ return std::string("format=") + info.name + (more.empty() ? "" : ";" + more); }

std::string size_text(const PresetInfo &info)
{ return "size=" + std::to_string(info.width) + "," + std::to_string(info.height); }

// Paints one pixel: red, green and blue of the pixel at (posX, posY).
using Painter = std::function<void(int posX, int posY, uint8_t *rgb)>;

// Renders a canvas painted by hand straight through the format of a description. Content is
// the rectangle the picture covers; an empty one leaves the color and level stretch nothing to
// see.
std::vector<uint8_t> render_canvas(const std::string &text, const Painter &paint,
                                   bool isContentWhole = false)
{
    ImageSpec spec = parsed(text);
    CANVAS_KIND kind = CANVAS_KIND::GRAY;
    REQUIRE(spec.withFormat([&](ScreenFormat &format) {
        kind = format.canvasKind();
        return IMAGE_ERROR::NONE;
    }) == IMAGE_ERROR::NONE);
    Canvas canvas;
    const PictureSize size = spec.fit().size;
    REQUIRE(canvas.alloc(size.width, size.height, kind) == IMAGE_ERROR::NONE);
    for (int posY = 0; posY < canvas.height(); posY++)
    {
        uint8_t *pixel = canvas.row(posY);
        for (int posX = 0; posX < canvas.width(); posX++)
        {
            uint8_t rgb[3] = {0, 0, 0};
            paint(posX, posY, rgb);
            if (canvas.kind() == CANVAS_KIND::GRAY)
            {
                pixel[posX] = luma_of(rgb);
            }
            else
            {
                memcpy(pixel + posX * 3, rgb, 3);
            }
        }
    }
    const Rect content =
        isContentWhole ? Rect{0, 0, canvas.width(), canvas.height()} : Rect{0, 0, 0, 0};
    ImagePacket packet;
    REQUIRE(spec.withFormat([&](ScreenFormat &format) {
        return format.render(canvas, content, packet);
    }) == IMAGE_ERROR::NONE);
    return std::vector<uint8_t>(packet.data.get(), packet.data.get() + packet.size);
}

Painter flat(uint8_t red, uint8_t green, uint8_t blue)
{
    return [=](int, int, uint8_t *rgb) {
        rgb[0] = red;
        rgb[1] = green;
        rgb[2] = blue;
    };
}

// A pattern of pure black and white.
void paint_bilevel(int posX, int posY, uint8_t *rgb)
{
    const uint8_t level = (posX * 3 + posY * 5) % 7 < 3 ? 255 : 0;
    rgb[0] = rgb[1] = rgb[2] = level;
}

bool is_white(int posX, int posY) { return (posX * 3 + posY * 5) % 7 < 3; }

// A byte of a hi-res page is a screen hole when its offset in the 128-byte group is 120 or
// more.
bool is_screen_hole(size_t offset) { return (offset & 0x7F) >= 0x78; }

void check_page_filled(const uint8_t *page, uint8_t visible)
{
    for (size_t offset = 0; offset < kApplePage; offset++)
        REQUIRE(page[offset] == (is_screen_hole(offset) ? 0 : visible));
}

size_t apple_line_offset(int posY)
{ return ((posY & 7) << 10) | (((posY >> 3) & 7) << 7) | ((posY >> 6) * 40); }

// Dot number dot of a line: seven a byte, leftmost in bit 0; double hi-res alternates the aux
// page and the main one a byte.
bool is_dot_lit(const std::vector<uint8_t> &packet, int posY, int dot, int banks)
{
    const int byteIdx = dot / 7;
    size_t offset = apple_line_offset(posY) + byteIdx;
    if (banks == 2)
        offset = (byteIdx & 1) * kApplePage + apple_line_offset(posY) + byteIdx / 2;
    return (packet[offset] >> (dot % 7)) & 1;
}

bool is_gap_zero(const uint8_t *frame)
{
    for (size_t idx = 0; idx < kCGAGap; idx++)
    {
        if (frame[kCGABank + idx] != 0)
            return false;
    }
    return true;
}

// Eight colors in blocks of 40 x 25.
void paint_eight_colors(int posX, int posY, uint8_t *rgb)
{
    const int color = (posX / 40 + posY / 25) % 8;
    rgb[0] = color & 1 ? 255 : 0;
    rgb[1] = color & 2 ? 255 : 0;
    rgb[2] = color & 4 ? 255 : 0;
}

// The same blocks, away from the ends of the levels.
void paint_eight_shades(int posX, int posY, uint8_t *rgb)
{
    paint_eight_colors(posX, posY, rgb);
    for (int chan = 0; chan < 3; chan++)
        rgb[chan] = rgb[chan] != 0 ? 240 : 16;
}

// The level a palette register value shows.
int dac_level(int value) { return (value * 255 + 31) / 63; }
int vbxe_level(int value) { return (value & 0xFE) | (value >> 7); }

// A 768 byte palette, then a byte a pixel that shows the painted color through it.
void check_palette_pixels(const char *spec, int width, int height, int (*shownLevel)(int))
{
    const std::vector<uint8_t> packet = render_canvas(spec, paint_eight_shades);
    REQUIRE(packet.size() == kPaletteFrame + static_cast<size_t>(width) * height);
    for (int posY = 0; posY < height; posY++)
    {
        for (int posX = 0; posX < width; posX++)
        {
            const uint8_t *entry = &packet[packet[kPaletteFrame + posY * width + posX] * 3];
            uint8_t expected[3];
            paint_eight_shades(posX, posY, expected);
            for (int chan = 0; chan < 3; chan++)
                REQUIRE(abs(shownLevel(entry[chan]) - expected[chan]) <= 16);
        }
    }
}

std::string upper_case(std::string text)
{
    for (char &letter : text)
        letter = static_cast<char>(toupper(static_cast<unsigned char>(letter)));
    return text;
}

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

TEST_CASE("every preset makes a packet of its size, the same each time")
{
    for (const PresetInfo &info : kPresets)
    {
        CAPTURE(info.name);
        for (const char *image : kImages)
        {
            CAPTURE(image);
            Result result = convert_file(image, preset_spec(info));
            REQUIRE(result.error == IMAGE_ERROR::NONE);
            CHECK(result.packet.size() == palette_bytes(info) + info.pixelBytes);
        }
        CHECK(convert_file("jpeg_odd_333x197.jpg", preset_spec(info)).packet ==
              convert_file("jpeg_odd_333x197.jpg", preset_spec(info)).packet);
    }
}

TEST_CASE("the header of every open preset says what the packet holds")
{
    for (const PresetInfo &info : kPresets)
    {
        if (info.isLocked)
            continue;
        CAPTURE(info.name);
        Result plain = convert_file("jpeg_odd_333x197.jpg", preset_spec(info));
        Result headed = convert_file("jpeg_odd_333x197.jpg", preset_spec(info, "header"));
        REQUIRE(plain.error == IMAGE_ERROR::NONE);
        REQUIRE(headed.error == IMAGE_ERROR::NONE);
        REQUIRE(headed.packet.size() == 8 + plain.packet.size());
        CHECK(std::vector<uint8_t>(headed.packet.begin() + 8, headed.packet.end()) ==
              plain.packet);
        const uint8_t expected[8] = {static_cast<uint8_t>(info.width),
                                     static_cast<uint8_t>(info.width >> 8),
                                     static_cast<uint8_t>(info.height),
                                     static_cast<uint8_t>(info.height >> 8),
                                     static_cast<uint8_t>(info.bitsPerPixel),
                                     static_cast<uint8_t>(info.paletteEntryBytes),
                                     static_cast<uint8_t>(info.paletteEntries),
                                     static_cast<uint8_t>(info.paletteEntries >> 8)};
        CHECK(memcmp(headed.packet.data(), expected, 8) == 0);
    }
}

TEST_CASE("the Adam and the MSX name the same screen")
{
    CHECK(parsed("format=adam-gr2") == parsed("format=msx-sc2"));
    CHECK(parsed("format=adam-gr2;dither=none;fit=contain") ==
          parsed("format=msx-sc2;dither=none;fit=contain"));
    for (const char *image : {"jpeg_odd_333x197.jpg", "png_gray2.png", "jpeg_tiny_64x48.jpg"})
    {
        CAPTURE(image);
        CHECK(convert_file(image, "format=adam-gr2").packet ==
              convert_file(image, "format=msx-sc2").packet);
    }
}

TEST_CASE("preset names ignore case")
{
    for (const PresetInfo &info : kPresets)
    {
        CAPTURE(info.name);
        CHECK(parsed("FORMAT=" + upper_case(info.name)) == parsed(preset_spec(info)));
        CHECK(parsed(" Format = " + upper_case(info.name) + " ; DITHER = NONE ") ==
              parsed(preset_spec(info, "dither=none")));
    }
    CHECK(parsed("format=CoCo3-320;PALETTE=GIME;Colors=4") ==
          parsed("format=coco3-320;palette=gime;colors=4"));
    CHECK(parsed("format=Apple2-HGR") == parsed("format=apple2-hgr"));
    CHECK(parsed("palette=APPLE2;size=16,16").output().palette ==
          parsed("palette=apple2;size=16,16").output().palette);
}

TEST_CASE("a preset with no fit covers the screen")
{
    for (const PresetInfo &info : kPresets)
    {
        CAPTURE(info.name);
        const ImageSpec spec = parsed(preset_spec(info));
        CHECK(spec.fit().choice.mode == FIT_MODE::COVER);
        CHECK(spec.fit().choice.anchor == Anchor());
        CHECK(spec.fit().size.width == info.width);
        CHECK(spec.fit().size.height == info.height);
    }
}

TEST_CASE("a locked screen refuses a size, palette, colors, planes, background or header")
{
    for (const PresetInfo &info : kPresets)
    {
        if (!info.isLocked)
            continue;
        CAPTURE(info.name);
        const std::string other =
            "size=" + std::to_string(info.width + 1) + "," + std::to_string(info.height);
        for (const char *refused :
             {"palette=mono", "palette=apple2", "palette=ff0000,00ff00", "colors=2",
              "colors=4;palette=atari", "planes=0", "planes=1", "bg=0", "bg=1", "header",
              "size=8,8", "size=,8", "size=64", "size=2048,2048"})
        {
            CAPTURE(refused);
            CHECK(parse_error(preset_spec(info, refused)) == IMAGE_ERROR::UNSUPPORTED);
            CHECK(parse_error(std::string(refused) + ";" + preset_spec(info)) ==
                  IMAGE_ERROR::UNSUPPORTED);
        }
        CHECK(parse_error(preset_spec(info, other)) == IMAGE_ERROR::UNSUPPORTED);
        CHECK(parse_error(other + ";" + preset_spec(info)) == IMAGE_ERROR::UNSUPPORTED);

        // What the layout leaves free.
        const ImageSpec plain = parsed(preset_spec(info));
        CHECK(parsed(preset_spec(info, size_text(info))) == plain);
        CHECK(parsed(size_text(info) + ";" + preset_spec(info)) == plain);
        CHECK(parsed(preset_spec(info, "fit=contain,nw")).fit().choice.mode ==
              FIT_MODE::CONTAIN);
        CHECK(parsed(preset_spec(info, "fit=none,se")).fit().choice.anchor.horizontal ==
              ALIGN::END);
        CHECK(parsed(preset_spec(info, "fit=fill")).fit().choice.mode == FIT_MODE::FILL);
        CHECK(parsed(preset_spec(info, "contrast=off")).output().contrast == false);
        CHECK(parsed(preset_spec(info, "dither=none")).output().dither == DITHER_MODE::NONE);
        CHECK(parsed(preset_spec(info, "pixel=2,3")).fit().pixel == PixelShape{2, 3});
        CHECK(parse_error(preset_spec(info, "size=" + std::to_string(info.width) + "," +
                                                std::to_string(info.height) +
                                                ";fit=shrink,n;dither=fs;contrast=on")) ==
              IMAGE_ERROR::NONE);
    }
}

TEST_CASE("the screens that are not locked take every setting")
{
    CHECK(parse_error("format=coco-pmode4;size=128,96") == IMAGE_ERROR::NONE);
    CHECK(parse_error("format=coco-pmode4;palette=ff0000,00ff00;colors=2") ==
          IMAGE_ERROR::NONE);
    CHECK(parse_error("format=coco3-320;size=160,100;colors=4;fit=contain,n") ==
          IMAGE_ERROR::NONE);
    CHECK(parse_error("format=coco3-320;palette=gime;colors=16;bg=0") == IMAGE_ERROR::NONE);
    CHECK(parse_error("format=coco3-320;colors=3;planes=1") == IMAGE_ERROR::NONE);
    CHECK(parse_error("format=coco3-320;palette=mono;colors=2") == IMAGE_ERROR::NONE);

    // 16 of 64 colors is the preset's; fewer, and another size, change the packet.
    Result fewer = convert_file("jpeg_odd_333x197.jpg", "format=coco3-320;colors=4");
    REQUIRE(fewer.error == IMAGE_ERROR::NONE);
    CHECK(fewer.packet.size() == 4 + 320 * 200 / 4);
    Result smaller =
        convert_file("jpeg_odd_333x197.jpg", "format=coco3-320;size=160,100;header");
    REQUIRE(smaller.error == IMAGE_ERROR::NONE);
    CHECK(smaller.packet.size() == 8 + 16 + 160 * 100 / 2);
    Result bigger = convert_file("jpeg_odd_333x197.jpg", "format=coco-pmode4;size=512,384");
    REQUIRE(bigger.error == IMAGE_ERROR::NONE);
    CHECK(bigger.packet.size() == 512 / 8 * 384);
}

TEST_CASE("every preset takes the settings that apply to every screen")
{
    for (const PresetInfo &info : kPresets)
    {
        CAPTURE(info.name);
        const Result plain = convert_file("jpeg_odd_333x197.jpg", preset_spec(info));
        REQUIRE(plain.error == IMAGE_ERROR::NONE);
        for (const char *more : {"fit=contain", "fit=fill", "fit=none,nw", "fit=shrink,s",
                                 "fit=cover,e", "pixel=2,1", "dither=none", "contrast=off"})
        {
            CAPTURE(more);
            const Result changed =
                convert_file("jpeg_odd_333x197.jpg", preset_spec(info, more));
            REQUIRE(changed.error == IMAGE_ERROR::NONE);
            CHECK(changed.packet.size() == plain.packet.size());
        }
        CHECK(convert_file("jpeg_odd_333x197.jpg", preset_spec(info, "fit=contain")).packet !=
              plain.packet);
        CHECK(convert_file("jpeg_odd_333x197.jpg", preset_spec(info, "contrast=off")).packet !=
              plain.packet);
        CHECK(convert_file("jpeg_odd_333x197.jpg", preset_spec(info, "dither=none")).packet !=
              plain.packet);
    }
}

TEST_CASE("the gime palette serves any description")
{
    const ImageSpec gime = parsed("palette=gime;colors=8;size=32,16");
    CHECK(gime.output().palette.count() == 64);
    CHECK(gime.output().palette.stride() == 1);
    CHECK(memcmp(gime.output().palette.rgb(), kGIMERGB.data(), 192) == 0);
    CHECK(parse_error("palette=gime;size=32,16") == IMAGE_ERROR::UNSUPPORTED);
}

TEST_CASE("PMODE 4 rows are 32 bytes, leftmost pixel in the high bit, 1 white")
{
    const std::vector<uint8_t> packet =
        render_canvas("format=coco-pmode4;dither=none;contrast=off", paint_bilevel);
    REQUIRE(packet.size() == 6144);
    for (int posY = 0; posY < 192; posY++)
    {
        for (int posX = 0; posX < 256; posX++)
            REQUIRE(((packet[posY * 32 + posX / 8] >> (7 - posX % 8)) & 1) ==
                    (is_white(posX, posY) ? 1 : 0));
    }
}

TEST_CASE("CoCo 3 palette registers are six bits, darkest first")
{
    for (const char *image : kImages)
    {
        CAPTURE(image);
        Result result = convert_file(image, "format=coco3-320");
        REQUIRE(result.error == IMAGE_ERROR::NONE);
        for (size_t idx = 0; idx < 16; idx++)
        {
            CHECK(result.packet[idx] <= 63);
            if (idx > 0)
                CHECK(luma_of(&kGIMERGB[result.packet[idx] * 3]) >=
                      luma_of(&kGIMERGB[result.packet[idx - 1] * 3]));
        }
    }
}

TEST_CASE("CoCo 3 pixels are palette slots, two a byte, left pixel in the high nibble")
{
    // Four colors a picture holds are found whole, and decode through the registers.
    const uint8_t registers[4] = {0, 63, 36, 9};
    const Painter paint = [&](int posX, int posY, uint8_t *rgb) {
        memcpy(rgb, &kGIMERGB[registers[(posX / 8 + posY / 4) % 4] * 3], 3);
    };
    const std::vector<uint8_t> packet =
        render_canvas("format=coco3-320;size=64,40;colors=4;contrast=off", paint, true);
    REQUIRE(packet.size() == 4 + 64 * 40 / 4);
    for (int posY = 0; posY < 40; posY++)
    {
        for (int posX = 0; posX < 64; posX++)
        {
            const uint8_t slot =
                (packet[4 + posY * 16 + posX / 4] >> (6 - 2 * (posX % 4))) & 3;
            CAPTURE(posX);
            CAPTURE(posY);
            uint8_t expected[3];
            paint(posX, posY, expected);
            CHECK(memcmp(&kGIMERGB[packet[slot] * 3], expected, 3) == 0);
        }
    }
}

TEST_CASE("SCREEN 5 palette registers are 0RRR0BBB then 00000GGG, darkest first")
{
    for (const char *image : kImages)
    {
        CAPTURE(image);
        Result result = convert_file(image, "format=msx-sc5");
        REQUIRE(result.error == IMAGE_ERROR::NONE);
        REQUIRE(result.packet.size() == 32 + kScreen5Pixels);
        float lastLuma = 0;
        for (size_t idx = 0; idx < 16; idx++)
        {
            CHECK((result.packet[2 * idx] & 0x88) == 0);
            CHECK((result.packet[2 * idx + 1] & 0xF8) == 0);
            const uint8_t rgb[3] = {kV9938Level[(result.packet[2 * idx] >> 4) & 7],
                                    kV9938Level[result.packet[2 * idx + 1] & 7],
                                    kV9938Level[result.packet[2 * idx] & 7]};
            const float luma = luma_of(rgb);
            CHECK(luma >= lastLuma);
            lastLuma = luma;
        }
    }
}

TEST_CASE("SCREEN 5 pixels decode through the registers")
{
    // Four colors on the 3-bit grid are found whole.
    const uint8_t colors[4][3] = {{0, 0, 0}, {255, 255, 255}, {219, 36, 109}, {36, 182, 73}};
    const Painter paint = [&](int posX, int posY, uint8_t *rgb) {
        memcpy(rgb, colors[(posX / 16 + posY / 8) % 4], 3);
    };
    const std::vector<uint8_t> packet =
        render_canvas("format=msx-sc5;dither=none;contrast=off", paint, true);
    REQUIRE(packet.size() == 32 + kScreen5Pixels);
    for (int posY = 0; posY < 212; posY++)
    {
        for (int posX = 0; posX < 256; posX++)
        {
            const uint8_t pair = packet[32 + posY * 128 + posX / 2];
            const uint8_t slot = posX % 2 == 0 ? pair >> 4 : pair & 15;
            CAPTURE(posX);
            CAPTURE(posY);
            const uint8_t shown[3] = {kV9938Level[(packet[2 * slot] >> 4) & 7],
                                      kV9938Level[packet[2 * slot + 1] & 7],
                                      kV9938Level[packet[2 * slot] & 7]};
            uint8_t expected[3];
            paint(posX, posY, expected);
            CHECK(memcmp(shown, expected, 3) == 0);
        }
    }
}

TEST_CASE("SCREEN 8 bytes are green, red and blue 3-3-2")
{
    const Painter paint = [](int posX, int posY, uint8_t *rgb) {
        const int byte = (posX + 7 * posY) % 256;
        rgb[0] = kV9938Level[(byte >> 2) & 7];
        rgb[1] = kV9938Level[byte >> 5];
        rgb[2] = kV9938BlueLevel[byte & 3];
    };
    const std::vector<uint8_t> packet =
        render_canvas("format=msx-sc8;dither=none;contrast=off", paint, true);
    REQUIRE(packet.size() == kScreen8Frame);
    for (int posY = 0; posY < 212; posY++)
    {
        for (int posX = 0; posX < 256; posX++)
        {
            CAPTURE(posX);
            CAPTURE(posY);
            CHECK(packet[posY * 256 + posX] == (posX + 7 * posY) % 256);
        }
    }
}

TEST_CASE("the apple2 palette serves any description")
{
    const ImageSpec apple = parsed("palette=apple2;size=32,16");
    CHECK(apple.output().palette.count() == 16);
    CHECK(apple.output().palette.stride() == 1);
    CHECK(apple.output().valueBits() == 4);
    CHECK(memcmp(apple.output().palette.rgb(), kAppleLoresRGB, 48) == 0);

    Result sixteen = convert_file("jpeg_tiny_64x48.jpg", "palette=apple2;size=32,16");
    REQUIRE(sixteen.error == IMAGE_ERROR::NONE);
    CHECK(sixteen.packet.size() == 32 / 2 * 16);
}

TEST_CASE("an all white hi-res page lights every dot and leaves the screen holes zero")
{
    const std::vector<uint8_t> hgr = render_canvas("format=apple2-hgr", flat(255, 255, 255));
    REQUIRE(hgr.size() == kApplePage);
    check_page_filled(hgr.data(), 0x7F);

    for (const char *name : {"apple2-dhgr-mono", "apple2-dhgr"})
    {
        CAPTURE(name);
        const std::vector<uint8_t> packet =
            render_canvas(std::string("format=") + name, flat(255, 255, 255));
        REQUIRE(packet.size() == 2 * kApplePage);
        check_page_filled(packet.data(), 0x7F);
        check_page_filled(packet.data() + kApplePage, 0x7F);
    }
}

TEST_CASE("an all black hi-res frame is empty")
{
    for (const char *name : {"apple2-hgr", "apple2-dhgr-mono", "apple2-dhgr"})
    {
        CAPTURE(name);
        for (uint8_t byte : render_canvas(std::string("format=") + name, flat(0, 0, 0)))
            REQUIRE(byte == 0);
    }
}

TEST_CASE("hi-res dots are seven a byte, leftmost in bit 0, in the interleaved line order")
{
    const std::vector<uint8_t> packet =
        render_canvas("format=apple2-hgr;dither=none;contrast=off", paint_bilevel);
    REQUIRE(packet.size() == kApplePage);
    for (int posY = 0; posY < 192; posY++)
    {
        for (int posX = 0; posX < 280; posX++)
            REQUIRE(is_dot_lit(packet, posY, posX, 1) == is_white(posX, posY));
    }
    for (size_t offset = 0; offset < kApplePage; offset++)
    {
        if (is_screen_hole(offset))
            REQUIRE(packet[offset] == 0);
        else
            REQUIRE((packet[offset] & 0x80) == 0);
    }
}

TEST_CASE("double hi-res mono alternates the aux and main pages a byte")
{
    const std::vector<uint8_t> packet =
        render_canvas("format=apple2-dhgr-mono;dither=none;contrast=off", paint_bilevel);
    REQUIRE(packet.size() == 2 * kApplePage);
    for (int posY = 0; posY < 192; posY++)
    {
        for (int posX = 0; posX < 560; posX++)
            REQUIRE(is_dot_lit(packet, posY, posX, 2) == is_white(posX, posY));
    }
}

TEST_CASE("double hi-res color packs four dots a pixel across aux and main bytes")
{
    // Lo-res color n shows as the dots (n >> 1) | ((n & 1) << 3), dot 0 in bit 0; four bytes
    // (aux, main, aux, main) carry 28 dots, so seven pixels, and the pattern repeats.
    for (int color : {1, 3, 6, 9, 14})
    {
        CAPTURE(color);
        const uint8_t *rgb = &kAppleLoresRGB[color * 3];
        const std::vector<uint8_t> packet =
            render_canvas("format=apple2-dhgr", flat(rgb[0], rgb[1], rgb[2]));
        REQUIRE(packet.size() == 2 * kApplePage);
        const unsigned pixelDots = (color >> 1) | ((color & 1) << 3);
        for (size_t posY = 0; posY < 192; posY++)
        {
            for (size_t byteIdx = 0; byteIdx < 80; byteIdx++)
            {
                uint8_t expected = 0;
                for (size_t bit = 0; bit < 7; bit++)
                {
                    const size_t dot = byteIdx * 7 + bit;
                    if (pixelDots & (1u << (dot % 4)))
                        expected |= static_cast<uint8_t>(1u << bit);
                }
                const size_t offset =
                    (byteIdx & 1) * kApplePage + apple_line_offset(posY) + byteIdx / 2;
                REQUIRE(packet[offset] == expected);
            }
        }
        for (size_t offset = 0; offset < kApplePage; offset++)
        {
            if (is_screen_hole(offset))
            {
                REQUIRE(packet[offset] == 0);
                REQUIRE(packet[kApplePage + offset] == 0);
            }
        }
    }
}

TEST_CASE("double hi-res color decodes back to the colors of the picture")
{
    const std::vector<uint8_t> packet = render_canvas(
        "format=apple2-dhgr;dither=none;contrast=off", [](int posX, int posY, uint8_t *rgb) {
            memcpy(rgb, &kAppleLoresRGB[((posX * 5 + posY * 3 + posX / 7) % 16) * 3], 3);
        });
    REQUIRE(packet.size() == 2 * kApplePage);
    for (int posY = 0; posY < 192; posY++)
    {
        for (int posX = 0; posX < 140; posX++)
        {
            const int color = (posX * 5 + posY * 3 + posX / 7) % 16;
            for (int dot = 0; dot < 4; dot++)
                REQUIRE(is_dot_lit(packet, posY, posX * 4 + dot, 2) ==
                        ((kAppleLoresDots[color] >> dot) & 1));
        }
    }
}

TEST_CASE("CGA frames leave the 192 byte gap zero and clear the top bits of the select")
{
    for (const char *image : kImages)
    {
        for (const char *more : {"", "fit=contain", "dither=none"})
        {
            CAPTURE(image);
            CAPTURE(more);
            Result mode4 = convert_file(image, std::string("format=cga;") + more);
            Result mode6 = convert_file(image, std::string("format=cga-640;") + more);
            REQUIRE(mode4.error == IMAGE_ERROR::NONE);
            REQUIRE(mode6.error == IMAGE_ERROR::NONE);
            REQUIRE(mode4.packet.size() == 1 + kCGAFrame);
            CHECK(is_gap_zero(mode4.packet.data() + 1));
            CHECK(is_gap_zero(mode6.packet.data()));
            CHECK((mode4.packet[0] & 0xC0) == 0);
        }
    }
}

TEST_CASE("CGA mode 4 puts even rows, a gap, then odd rows, and names its select")
{
    // Black, green, red and brown are palette 0 at low intensity with a black background.
    const uint8_t colors[4] = {0, 2, 4, 6};
    const Painter paint = [&](int posX, int posY, uint8_t *rgb) {
        memcpy(rgb, &kCGARGB[colors[(posX + 2 * posY + posX / 4) % 4] * 3], 3);
    };
    const std::vector<uint8_t> packet =
        render_canvas("format=cga;dither=none;contrast=off", paint);
    REQUIRE(packet.size() == 1 + kCGAFrame);
    CHECK(packet[0] == 0x00);
    for (int posY = 0; posY < 200; posY++)
    {
        for (int posX = 0; posX < 320; posX++)
        {
            const size_t offset =
                1 + (posY & 1) * kCGABankStride + (posY >> 1) * 80 + posX / 4;
            const int value = (packet[offset] >> (6 - 2 * (posX % 4))) & 3;
            REQUIRE(value == (posX + 2 * posY + posX / 4) % 4);
        }
    }
}

TEST_CASE("CGA mode 6 is one bit a pixel in the same banks")
{
    const std::vector<uint8_t> packet =
        render_canvas("format=cga-640;dither=none;contrast=off", paint_bilevel);
    REQUIRE(packet.size() == kCGAFrame);
    for (int posY = 0; posY < 200; posY++)
    {
        for (int posX = 0; posX < 640; posX++)
        {
            const size_t offset = (posY & 1) * kCGABankStride + (posY >> 1) * 80 + posX / 8;
            REQUIRE(((packet[offset] >> (7 - posX % 8)) & 1) ==
                    (is_white(posX, posY) ? 1 : 0));
        }
    }
}

TEST_CASE("VGA palette values are six bits and the entries it does not use are black")
{
    for (const char *image : kImages)
    {
        CAPTURE(image);
        Result result = convert_file(image, "format=vga");
        REQUIRE(result.error == IMAGE_ERROR::NONE);
        for (size_t idx = 0; idx < 768; idx++)
            CHECK(result.packet[idx] <= 63);
    }
    // Eight colors take eight entries.
    const std::vector<uint8_t> packet =
        render_canvas("format=vga;contrast=off", paint_eight_colors);
    REQUIRE(packet.size() == 768 + 64000);
    for (size_t idx = 8 * 3; idx < 768; idx++)
        CHECK(packet[idx] == 0);
}

TEST_CASE("VGA pixels are bytes through the palette, rows top to bottom")
{ check_palette_pixels("format=vga;contrast=off", 320, 200, dac_level); }

TEST_CASE("VBXE palette bytes are even and the entries it does not use are zero")
{
    for (const char *image : kImages)
    {
        CAPTURE(image);
        Result result = convert_file(image, "format=atari-vbxe");
        REQUIRE(result.error == IMAGE_ERROR::NONE);
        for (size_t idx = 0; idx < kPaletteFrame; idx++)
            CHECK((result.packet[idx] & 1) == 0);
    }
    // Eight colors take eight entries.
    const std::vector<uint8_t> packet =
        render_canvas("format=atari-vbxe;contrast=off", paint_eight_colors);
    REQUIRE(packet.size() == kPaletteFrame + 61440);
    for (size_t idx = 8 * 3; idx < kPaletteFrame; idx++)
        CHECK(packet[idx] == 0);
}

TEST_CASE("VBXE pixels are bytes through the palette, rows top to bottom")
{ check_palette_pixels("format=atari-vbxe;contrast=off", 320, 192, vbxe_level); }

TEST_CASE("VBXE shows full white as 255 and black as 0")
{
    for (const int level : {0, 255})
    {
        CAPTURE(level);
        const std::vector<uint8_t> packet =
            render_canvas("format=atari-vbxe;contrast=off",
                          flat(static_cast<uint8_t>(level), static_cast<uint8_t>(level),
                               static_cast<uint8_t>(level)));
        for (size_t chan = 0; chan < 3; chan++)
            CHECK(vbxe_level(packet[packet[kPaletteFrame] * 3 + chan]) == level);
    }
}

TEST_CASE("Graphics II color bytes name two colors from 1 to 15")
{
    for (const char *image : kImages)
    {
        CAPTURE(image);
        Result result = convert_file(image, "format=adam-gr2");
        REQUIRE(result.error == IMAGE_ERROR::NONE);
        for (size_t idx = kTMS9918Table; idx < 2 * kTMS9918Table; idx++)
        {
            const uint8_t colors = result.packet[idx];
            REQUIRE((colors >> 4) >= 1);
            REQUIRE((colors & 15) >= 1);
        }
    }
}

TEST_CASE("Graphics II is the pattern table then the color table, in bank and cell order")
{
    // Each 8 x 1 cell holds two colors of the chip's palette, both present.
    const auto colorOf = [](int posX, int posY) {
        const int cell = posX / 8;
        const int bit = ((posX % 8) >> ((cell + posY) % 3)) & 1;
        return bit ? 2 + (cell * 3 + posY) % 14 : 2 + (cell * 5 + posY * 7 + 6) % 13;
    };
    const Painter paint = [&](int posX, int posY, uint8_t *rgb) {
        for (int chan = 0; chan < 3; chan++)
            rgb[chan] = static_cast<uint8_t>(kTMS9918RGB[colorOf(posX, posY)][chan]);
    };
    for (const char *more : {"dither=none", "dither=fs"})
    {
        CAPTURE(more);
        const std::vector<uint8_t> packet =
            render_canvas(std::string("format=adam-gr2;contrast=off;") + more, paint);
        REQUIRE(packet.size() == 2 * kTMS9918Table);
        for (int posY = 0; posY < 192; posY++)
        {
            for (int cell = 0; cell < 32; cell++)
            {
                const size_t offset =
                    (posY / 64) * 2048 + ((posY / 8) % 8 * 32 + cell) * 8 + posY % 8;
                const uint8_t bits = packet[offset];
                const uint8_t pair = packet[kTMS9918Table + offset];
                for (int idx = 0; idx < 8; idx++)
                {
                    const int posX = cell * 8 + idx;
                    const int shown = (bits & (0x80 >> idx)) ? pair >> 4 : pair & 15;
                    REQUIRE(shown == colorOf(posX, posY));
                }
            }
        }
    }
}

TEST_CASE("ZX Spectrum packets are 6912 bytes with FLASH clear in every attribute")
{
    for (const char *image : kImages)
    {
        CAPTURE(image);
        Result result = convert_file(image, "format=zx-scr");
        REQUIRE(result.error == IMAGE_ERROR::NONE);
        REQUIRE(result.packet.size() == kZXSpectrumFrame);
        for (size_t idx = kZXSpectrumBitmap; idx < kZXSpectrumFrame; idx++)
            REQUIRE((result.packet[idx] & 0x80) == 0);
    }
}

TEST_CASE("ZX Spectrum is the bitmap in screen row order then one attribute per 8 x 8 cell")
{
    // Each 8 x 8 cell holds two colors of one brightness half, never black.
    const auto colorOf = [](int posX, int posY) {
        const int cellX = posX / 8;
        const int cellY = posY / 8;
        const int half = (cellX + cellY) % 2;
        const int ink = 1 + (cellX + cellY * 3) % 7;
        const int paper = 1 + (ink + cellX % 6) % 7;
        const int bit = (posX % 8 + posY % 8 + cellX) % 3 == 0 || posX % 8 == posY % 8;
        return (bit ? ink : paper) + 8 * half;
    };
    const Painter paint = [&](int posX, int posY, uint8_t *rgb) {
        for (int chan = 0; chan < 3; chan++)
            rgb[chan] = static_cast<uint8_t>(kZXSpectrumRGB[colorOf(posX, posY)][chan]);
    };
    for (const char *more : {"dither=none", "dither=fs"})
    {
        CAPTURE(more);
        const std::vector<uint8_t> packet =
            render_canvas(std::string("format=zx-scr;contrast=off;") + more, paint);
        REQUIRE(packet.size() == kZXSpectrumFrame);
        for (int posY = 0; posY < 192; posY++)
        {
            for (int cellX = 0; cellX < 32; cellX++)
            {
                const size_t offset =
                    (posY / 64) * 2048 + (posY % 8) * 256 + (posY / 8 % 8) * 32 + cellX;
                const uint8_t bits = packet[offset];
                const uint8_t attr = packet[6144 + (posY / 8) * 32 + cellX];
                const int ink = attr & 7;
                const int paper = (attr >> 3) & 7;
                const int bright = (attr >> 6) & 1;
                for (int idx = 0; idx < 8; idx++)
                {
                    const int posX = cellX * 8 + idx;
                    const int shown = ((bits & (0x80 >> idx)) ? ink : paper) + 8 * bright;
                    REQUIRE(shown == colorOf(posX, posY));
                }
            }
        }
    }
}

TEST_CASE("C64 hires packets are 9000 bytes")
{
    for (const char *image : kImages)
    {
        CAPTURE(image);
        Result result = convert_file(image, "format=c64-hires");
        REQUIRE(result.error == IMAGE_ERROR::NONE);
        REQUIRE(result.packet.size() == kC64Frame);
    }
}

TEST_CASE("C64 hires is the bitmap in cell order then one screen RAM byte per 8 x 8 cell")
{
    // Each 8 x 8 cell holds two different colors of the palette.
    const auto colorOf = [](int posX, int posY) {
        const int cellX = posX / 8;
        const int cellY = posY / 8;
        const int ink = (cellX + cellY * 5) % 16;
        const int paper = (ink + 1 + (cellX * 3 + cellY) % 15) % 16;
        const int bit = (posX % 8 + posY % 8 + cellX) % 3 == 0 || posX % 8 == posY % 8;
        return bit ? ink : paper;
    };
    const Painter paint = [&](int posX, int posY, uint8_t *rgb) {
        for (int chan = 0; chan < 3; chan++)
            rgb[chan] = static_cast<uint8_t>(kC64RGB[colorOf(posX, posY)][chan]);
    };
    for (const char *more : {"dither=none", "dither=fs"})
    {
        CAPTURE(more);
        const std::vector<uint8_t> packet =
            render_canvas(std::string("format=c64-hires;contrast=off;") + more, paint);
        REQUIRE(packet.size() == kC64Frame);
        for (int posY = 0; posY < 200; posY++)
        {
            for (int cellX = 0; cellX < 40; cellX++)
            {
                const uint8_t bits = packet[(posY / 8) * 320 + cellX * 8 + posY % 8];
                const uint8_t screenRAM = packet[kC64Bitmap + (posY / 8) * 40 + cellX];
                for (int idx = 0; idx < 8; idx++)
                {
                    const int posX = cellX * 8 + idx;
                    const int shown = (bits & (0x80 >> idx)) ? screenRAM >> 4 : screenRAM & 15;
                    REQUIRE(shown == colorOf(posX, posY));
                }
            }
        }
    }
}

TEST_CASE("without dither Graphics II passes no error between cells")
{
    // A color the chip lacks: with dither every cell differs, without it all are alike.
    const Painter paint = flat(128, 100, 60);
    const std::vector<uint8_t> none =
        render_canvas("format=adam-gr2;contrast=off;dither=none", paint);
    const std::vector<uint8_t> diffused =
        render_canvas("format=adam-gr2;contrast=off;dither=fs", paint);
    REQUIRE(none.size() == 2 * kTMS9918Table);
    bool isUniform = true;
    bool isDiffusedUniform = true;
    for (size_t idx = 0; idx < kTMS9918Table; idx++)
    {
        isUniform = isUniform && none[idx] == none[0] &&
                    none[kTMS9918Table + idx] == none[kTMS9918Table];
        isDiffusedUniform = isDiffusedUniform && diffused[idx] == diffused[0] &&
                            diffused[kTMS9918Table + idx] == diffused[kTMS9918Table];
    }
    CHECK(isUniform);
    CHECK(!isDiffusedUniform);
}
