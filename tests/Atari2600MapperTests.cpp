#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <cstdint>
#include <cstring>
#include <optional>
#include <string>
#include <vector>

#include "Atari2600Mapper.h"

namespace
{

// Bytes that step by 7 and by 8 across a page, so no signature turns up by chance and no two
// 4K banks open alike.
std::vector<uint8_t> image(size_t size)
{
    std::vector<uint8_t> bytes(size);
    for (size_t pos = 0; pos < size; pos++)
        bytes[pos] = static_cast<uint8_t>(pos * 7 + (pos >> 8));
    return bytes;
}

std::vector<uint8_t> with(std::vector<uint8_t> bytes, size_t offset, std::vector<uint8_t> code)
{
    std::copy(code.begin(), code.end(), bytes.begin() + offset);
    return bytes;
}

// Every 4K bank opens with the first one's 256 bytes, the RAM window a Super Chip board
// gives up, and the reset vector points past it.
std::vector<uint8_t> superChip(size_t size, uint16_t reset = 0xf100)
{
    auto bytes = image(size);
    for (size_t bank = 0x1000; bank < size; bank += 0x1000)
        std::copy(bytes.begin(), bytes.begin() + 0x100, bytes.begin() + bank);
    bytes[0x0ffc] = static_cast<uint8_t>(reset);
    bytes[0x0ffd] = static_cast<uint8_t>(reset >> 8);
    return bytes;
}

// The FujiNet cart's claim, and a hybrid's board after it, at $1F10 of the last 4K bank.
std::vector<uint8_t> tagged(std::vector<uint8_t> bytes, const std::string &tag)
{
    std::copy(tag.begin(), tag.end(), bytes.end() - 0x1000 + 0xf10);
    return bytes;
}

std::string mapper(const std::vector<uint8_t> &bytes)
{
    auto board = atari2600Mapper(bytes);
    return board.has_value() ? std::string(*board) : std::string("(none)");
}

} // namespace

TEST_CASE("an image with no board's code is placed by its size")
{
    CHECK(mapper(image(0x800)) == "2K");
    CHECK(mapper(image(0x1000)) == "4K");
    CHECK(mapper(image(0x2000)) == "F8");
    CHECK(mapper(image(0x28ff)) == "DPC");
    CHECK(mapper(image(0x2900)) == "DPC");
    CHECK(mapper(image(0x3000)) == "FA");
    CHECK(mapper(image(0x4000)) == "F6");
    CHECK(mapper(image(0x8000)) == "F4");
    CHECK(mapper(image(0x10000)) == "32IN1");
    CHECK(mapper(image(0x2100)) == "AR");
    CHECK(mapper(image(3 * 0x2100)) == "AR");
}

TEST_CASE("a size MAME would only guess at gets no board")
{
    CHECK(mapper(image(0xc00)) == "(none)");
    CHECK(mapper(image(0x2800)) == "(none)");
    CHECK(mapper(image(0x6000)) == "(none)");
}

TEST_CASE("each board is known by the code its games carry")
{
    CHECK(mapper(with(image(0x2000), 0x400, {0x20, 0x00, 0xd0, 0xc6, 0xc5})) == "FE");
    CHECK(mapper(with(image(0x2000), 0x400, {0x20, 0x00, 0xf0, 0x84, 0xd6})) == "FE");
    CHECK(mapper(with(image(0x2000), 0x400, {0x8d, 0xe0, 0x1f})) == "E0");
    CHECK(mapper(with(image(0x2000), 0x400, {0xad, 0xf3, 0xbf})) == "E0");
    CHECK(mapper(with(image(0x2000), 0x400, {0x8d, 0x40, 0x02})) == "UA");
    CHECK(mapper(with(image(0x800), 0x100, {0x9d, 0xff, 0xf3})) == "CV");
    CHECK(mapper(with(image(0x1000), 0x100, {0x99, 0x00, 0xf4})) == "CV");
    CHECK(mapper(with(image(0x1000), 0x100, {0x84, 0x3e, 0x9d})) == "3E");
    CHECK(mapper(with(image(0x1000), 0x100, {0xbd, 0xe5, 0xff, 0x95, 0x81})) == "AR");
    CHECK(mapper(with(image(0x2000), 0x400, {0x2c, 0xd0, 0xff})) == "FV");
    CHECK(mapper(with(image(0x4000), 0x400, {0x8d, 0xa0, 0x0f, 0xf0})) == "JVP");
    CHECK(mapper(with(image(0x4000), 0x400, {0xad, 0xe5, 0xff})) == "E7");
    CHECK(mapper(with(image(0x3000), 0x400, {0x8d, 0xe7, 0xff})) == "E7");
    CHECK(mapper(with(image(0x10000), 0x400, {0x8d, 0xf0, 0xff})) == "F0");
    CHECK(mapper(with(image(0x2000), 0x1ffc, {0x10, 0xd0, 0xff, 0xff})) == "F8SW");
}

TEST_CASE("3F wants both 8K signatures, or one twice in 32K or more")
{
    auto eightK = with(image(0x2000), 0x400, {0xa9, 0x01, 0x85, 0x3f});
    CHECK(mapper(eightK) == "F8");
    CHECK(mapper(with(eightK, 0x800, {0xa9, 0x02, 0x85, 0x3f})) == "3F");

    auto bigOnce = with(image(0x8000), 0x400, {0xa9, 0x0e, 0x85, 0x3f});
    CHECK(mapper(bigOnce) == "F4");
    CHECK(mapper(with(bigOnce, 0x4400, {0xa9, 0x0e, 0x85, 0x3f})) == "3F");
}

TEST_CASE("boards are tried in MAME's order")
{
    auto both = with(image(0x2000), 0x400, {0x8d, 0xe0, 0x1f});
    CHECK(mapper(with(both, 0x800, {0x20, 0x00, 0xd0, 0xc6, 0xc5})) == "FE");
    auto commaVid = with(image(0x1000), 0x100, {0x9d, 0xff, 0xf3});
    CHECK(mapper(with(commaVid, 0x200, {0x84, 0x3e, 0x9d})) == "3E");
}

TEST_CASE("a signature in the last place it could start is missed, as MAME misses it")
{
    CHECK(mapper(with(image(0x2000), 0x2000 - 3, {0x8d, 0x40, 0x02})) == "F8");
    CHECK(mapper(with(image(0x2000), 0x2000 - 4, {0x8d, 0x40, 0x02})) == "UA");
}

TEST_CASE("a Super Chip is fitted to F8, F6 and F4 boards only")
{
    CHECK(mapper(superChip(0x2000)) == "F8SC");
    CHECK(mapper(superChip(0x4000)) == "F6SC");
    CHECK(mapper(superChip(0x8000)) == "F4SC");
    CHECK(mapper(with(superChip(0x2000), 0x400, {0x8d, 0x40, 0x02})) == "UA");
    CHECK(mapper(superChip(0x3000)) == "FA");
}

TEST_CASE("a Super Chip needs a reset vector past its RAM window")
{
    CHECK(mapper(superChip(0x2000, 0xf0ff)) == "F8");
    CHECK(mapper(superChip(0x2000, 0xf100)) == "F8SC");
}

TEST_CASE("Dig Dug and Off the Wall have a Super Chip whatever their banks hold")
{
    CHECK(mapper(with(image(0x4000), 0x400, {0xa2, 0x7f, 0x9d, 0x00, 0xf0})) == "F6SC");
    CHECK(mapper(with(image(0x4000), 0x400, {0xae, 0xf6, 0xff, 0x4c, 0x00})) == "F6SC");
    CHECK(mapper(with(image(0x2000), 0x400, {0xa2, 0x7f, 0x9d, 0x00, 0xf0})) == "F8");
}

TEST_CASE("a FujiNet hybrid is named by the board after the cart's claim")
{
    CHECK(mapper(tagged(image(0x4000), "FUJIF6")) == "F6FN");
    CHECK(mapper(tagged(image(0x8000), "FUJIF4")) == "F4FN");
    CHECK(mapper(tagged(superChip(0x4000), "FUJIF6")) == "F6SCFN");
    CHECK(mapper(tagged(superChip(0x8000), "FUJIF4")) == "F4SCFN");
}

TEST_CASE("a FujiNet client, or a tag that doesn't fit the size, keeps the size's board")
{
    CHECK(mapper(tagged(image(0x4000), "FUJI")) == "F6");
    CHECK(mapper(tagged(image(0x4000), "FUJXF6")) == "F6");
    CHECK(mapper(tagged(image(0x4000), "FUJIF4")) == "F6");
    CHECK(mapper(tagged(image(0x8000), "FUJIF6")) == "F4");
    CHECK(mapper(tagged(image(0x2000), "FUJIF6")) == "F8");
    CHECK(mapper(tagged(image(0x10000), "FUJIF4")) == "32IN1");
}

TEST_CASE("a hybrid's tag outranks the signatures its code carries")
{
    CHECK(mapper(tagged(with(image(0x4000), 0x400, {0xad, 0xe5, 0xff}), "FUJIF6")) == "F6FN");
    CHECK(mapper(tagged(with(image(0x4000), 0x400, {0x8d, 0xa0, 0x0f, 0xf0}), "FUJIF6"))
          == "F6FN");
    auto threeF = with(with(image(0x8000), 0x400, {0xa9, 0x0e, 0x85, 0x3f}), 0x4400,
                       {0xa9, 0x0e, 0x85, 0x3f});
    CHECK(mapper(tagged(threeF, "FUJIF4")) == "F4FN");
}
