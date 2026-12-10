// Ported from MAME's src/devices/bus/vcs/vcs_slot.cpp, which carries this notice:
//
// Copyright (c) Fabio Priuli, Cowering
//
// Redistribution and use in source and binary forms, with or without modification, are
// permitted provided that the following conditions are met:
//
// 1. Redistributions of source code must retain the above copyright notice, this list of
//    conditions and the following disclaimer.
//
// 2. Redistributions in binary form must reproduce the above copyright notice, this list of
//    conditions and the following disclaimer in the documentation and/or other materials
//    provided with the distribution.
//
// 3. Neither the name of the copyright holder nor the names of its contributors may be used
//    to endorse or promote products derived from this software without specific prior
//    written permission.
//
// THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND ANY EXPRESS
// OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF
// MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE
// COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
// EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
// SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION)
// HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR
// TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
// SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

#include "Atari2600Mapper.h"

#include <algorithm>
#include <array>
#include <cstring>

#include "global_types.h"

namespace
{

using Image = std::span<const uint8_t>;

// MAME's scans stop one place short of the last a signature could start at; so do these.
size_t countOf(Image image, Image signature)
{
    size_t found = 0;
    for (size_t pos = 0; pos + signature.size() < image.size(); pos++)
        if (std::equal(signature.begin(), signature.end(), image.begin() + pos))
            found++;
    return found;
}

template <size_t LENGTH, size_t COUNT>
bool hasAny(Image image, const std::array<std::array<uint8_t, LENGTH>, COUNT> &signatures)
{
    for (const auto &signature : signatures)
        if (countOf(image, signature) > 0)
            return true;
    return false;
}

bool sized(Image image, std::initializer_list<size_t> sizes)
{
    return std::find(sizes.begin(), sizes.end(), image.size()) != sizes.end();
}

constexpr std::array<std::array<uint8_t, 3>, 1> SIG_DC = {{{0x8d, 0xf0, 0xff}}};
constexpr std::array<std::array<uint8_t, 3>, 1> SIG_3E = {{{0x84, 0x3e, 0x9d}}};
constexpr std::array<std::array<uint8_t, 5>, 4> SIG_FE = {{
    {0x20, 0x00, 0xd0, 0xc6, 0xc5}, {0x20, 0xc3, 0xf8, 0xa5, 0x82},
    {0xd0, 0xfb, 0x20, 0x73, 0xfe}, {0x20, 0x00, 0xf0, 0x84, 0xd6},
}};
constexpr std::array<std::array<uint8_t, 5>, 1> SIG_SS = {{{0xbd, 0xe5, 0xff, 0x95, 0x81}}};
constexpr std::array<std::array<uint8_t, 3>, 6> SIG_E0 = {{
    {0x8d, 0xe0, 0x1f}, {0x8d, 0xe0, 0x5f}, {0x8d, 0xe9, 0xff},
    {0xad, 0xe9, 0xff}, {0xad, 0xed, 0xff}, {0xad, 0xf3, 0xbf},
}};
constexpr std::array<std::array<uint8_t, 3>, 2> SIG_CV = {{{0x9d, 0xff, 0xf3}, {0x99, 0x00, 0xf4}}};
constexpr std::array<std::array<uint8_t, 3>, 1> SIG_FV = {{{0x2c, 0xd0, 0xff}}};
constexpr std::array<std::array<uint8_t, 4>, 2> SIG_JVP = {{
    {0x2c, 0xc0, 0xef, 0x60}, {0x8d, 0xa0, 0x0f, 0xf0},
}};
constexpr std::array<std::array<uint8_t, 3>, 1> SIG_UA = {{{0x8d, 0x40, 0x02}}};
constexpr std::array<uint8_t, 4> SIG_3F_8K_A = {0xa9, 0x01, 0x85, 0x3f};
constexpr std::array<uint8_t, 4> SIG_3F_8K_B = {0xa9, 0x02, 0x85, 0x3f};
constexpr std::array<uint8_t, 4> SIG_3F_32K = {0xa9, 0x0e, 0x85, 0x3f};
constexpr std::array<std::array<uint8_t, 3>, 2> SIG_E7 = {{{0xad, 0xe5, 0xff}, {0x8d, 0xe7, 0xff}}};
constexpr std::array<uint8_t, 4> SNOW_WHITE_VECTOR = {0x10, 0xd0, 0xff, 0xff};
constexpr std::array<std::array<uint8_t, 5>, 2> SIG_SUPER_CHIP = {{
    {0xa2, 0x7f, 0x9d, 0x00, 0xf0}, // Dig Dug
    {0xae, 0xf6, 0xff, 0x4c, 0x00}, // Off the Wall
}};

constexpr size_t SNOW_WHITE_VECTOR_AT = 0x1ffc;
constexpr size_t SUPER_CHIP_BANK = 0x1000;
constexpr size_t SUPER_CHIP_RAM = 0x100;
constexpr size_t RESET_VECTOR_AT = 0x0ffc;          // in the first 4K bank
constexpr size_t AR_LOAD = 0x2100;                  // a Supercharger load: 8K + its header

// An F6 or F4 game that gives its last bank's $1800-$1F1F to the FujiNet cart's mailbox puts the
// board's name after the cart's "FUJI" claim; a 16K or 32K FujiNet client has the claim alone.
struct Hybrid
{
    size_t size;
    std::string_view tag;
    std::string_view board;
    std::string_view superChipBoard;
};
constexpr Hybrid HYBRIDS[] = {
    {0x4000, "FUJIF6", "F6FN", "F6SCFN"},
    {0x8000, "FUJIF4", "F4FN", "F4SCFN"},
};
constexpr size_t HYBRID_TAG_AT = 0x0f10;            // $1F10, in the last 4K bank

// detect_mode*(), detect_*_mode3F() and detect_snowhite(), in identify_cart_type()'s order.
std::optional<std::string_view> fromCode(Image image)
{
    if (sized(image, {0x10000}) && hasAny(image, SIG_DC))
        return "F0";
    if (sized(image, {0x800, 0x1000}) && hasAny(image, SIG_3E))
        return "3E";
    if (sized(image, {0x2000}) && hasAny(image, SIG_FE))
        return "FE";
    if (sized(image, {0x800, 0x1000}) && hasAny(image, SIG_SS))
        return "AR";
    if (sized(image, {0x2000}) && hasAny(image, SIG_E0))
        return "E0";
    if (sized(image, {0x800, 0x1000}) && hasAny(image, SIG_CV))
        return "CV";
    if (sized(image, {0x2000}) && hasAny(image, SIG_FV))
        return "FV";
    if (sized(image, {0x2000, 0x4000}) && hasAny(image, SIG_JVP))
        return "JVP";
    if (sized(image, {0x2000}) && hasAny(image, SIG_UA))
        return "UA";
    // Both, as one alone is in a 3E game too
    if (sized(image, {0x2000}) && countOf(image, SIG_3F_8K_A) > 0
        && countOf(image, SIG_3F_8K_B) > 0)
        return "3F";
    if (image.size() >= 0x8000 && countOf(image, SIG_3F_32K) > 1)
        return "3F";
    if (sized(image, {0x2000, 0x4000}) && hasAny(image, SIG_E7))
        return "E7";
    // Stella's, not MAME's: a 12K E7 game exists, which by size alone would be FA
    if (sized(image, {0x3000}) && hasAny(image, SIG_E7))
        return "E7";
    if (sized(image, {0x2000})
        && std::equal(SNOW_WHITE_VECTOR.begin(), SNOW_WHITE_VECTOR.end(),
                      image.begin() + SNOW_WHITE_VECTOR_AT))
        return "F8SW";
    return std::nullopt;
}

// identify_cart_type()'s fallback, and Stella's Supercharger tapes, which MAME loads otherwise.
std::optional<std::string_view> fromSize(Image image)
{
    if (!image.empty() && image.size() % AR_LOAD == 0)
        return "AR";
    switch (image.size())
    {
    case 0x800:
        return "2K";
    case 0x1000:
        return "4K";
    case 0x2000:
        return "F8";
    case 0x28ff:
    case 0x2900:
        return "DPC";
    case 0x3000:
        return "FA";
    case 0x4000:
        return "F6";
    case 0x8000:
        return "F4";
    case 0x10000:
        return "32IN1";
    case 0x80000:
        return "3F";
    default:
        return std::nullopt;
    }
}

// detect_super_chip(): two 16K games by signature, else every 4K bank opening with the same
// 256 bytes, the RAM window the ROM can't use, and a reset vector past them.
bool hasSuperChip(Image image)
{
    if (image.size() == 0x4000 && hasAny(image, SIG_SUPER_CHIP))
        return true;
    for (size_t bank = SUPER_CHIP_BANK; bank < image.size(); bank += SUPER_CHIP_BANK)
        if (!std::equal(image.begin(), image.begin() + SUPER_CHIP_RAM, image.begin() + bank))
            return false;
    u16le_t reset;
    std::memcpy(&reset, &image[RESET_VECTOR_AT], sizeof(reset));
    return (reset & 0x0fff) >= SUPER_CHIP_RAM;
}

// Ahead of fromCode(): a hybrid's own code can carry another board's signature.
std::optional<std::string_view> fromHybridTag(Image image)
{
    for (const auto &hybrid : HYBRIDS)
    {
        if (image.size() != hybrid.size)
            continue;
        auto tag = image.subspan(image.size() - 0x1000 + HYBRID_TAG_AT, hybrid.tag.size());
        if (!std::equal(tag.begin(), tag.end(), hybrid.tag.begin()))
            return std::nullopt;
        return hasSuperChip(image) ? hybrid.superChipBoard : hybrid.board;
    }
    return std::nullopt;
}

} // namespace

std::optional<std::string_view> atari2600Mapper(Image image)
{
    auto hybrid = fromHybridTag(image);
    if (hybrid.has_value())
        return hybrid;

    auto board = fromCode(image);
    if (!board.has_value())
        board = fromSize(image);
    if (!board.has_value())
        return std::nullopt;

    // MAME fits the RAM to an 8K, 16K or 32K image; only F8, F6 and F4 boards map it.
    if (sized(image, {0x2000, 0x4000, 0x8000}) && hasSuperChip(image))
    {
        if (*board == "F8")
            return "F8SC";
        if (*board == "F6")
            return "F6SC";
        if (*board == "F4")
            return "F4SC";
    }
    return board;
}
