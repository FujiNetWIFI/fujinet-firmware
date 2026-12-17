#include "SpecText.h"

#include "string_view_utils.h"

#include <charconv>
#include <cstring>

namespace
{
constexpr std::string_view kBlanks = " \t\r\n\x9B"; // 0x9B is the Atari end of line
constexpr size_t kHexColorDigits = 6;
} // namespace

std::string_view trim_blanks(std::string_view text) { return mstr::trimmed(text, kBlanks); }

IMAGE_ERROR split_arguments(std::string_view text, ArgumentList &list)
{
    list.count = 0;
    std::string_view rest = text;
    for (;;)
    {
        if (list.count == kMaxSpecArguments)
            return IMAGE_ERROR::UNSUPPORTED;
        const bool last = rest.find(',') == std::string_view::npos;
        list.items[list.count++] = trim_blanks(mstr::takeUntil(rest, ','));
        if (last)
            return IMAGE_ERROR::NONE;
    }
}

IMAGE_ERROR parse_integer(std::string_view text, int minimum, int maximum, int &value)
{
    if (!mstr::isNumeric(text))
        return IMAGE_ERROR::UNSUPPORTED;
    int parsed = 0;
    const auto result = std::from_chars(text.data(), text.data() + text.size(), parsed);
    if (result.ec != std::errc() || parsed < minimum || parsed > maximum)
        return IMAGE_ERROR::UNSUPPORTED;
    value = parsed;
    return IMAGE_ERROR::NONE;
}

IMAGE_ERROR parse_hex_color(std::string_view text, uint8_t rgb[3])
{
    if (text.size() != kHexColorDigits)
        return IMAGE_ERROR::UNSUPPORTED;
    uint8_t parsed[3];
    for (int chan = 0; chan < 3; chan++)
    {
        const char *digits = text.data() + chan * 2;
        const auto result = std::from_chars(digits, digits + 2, parsed[chan], 16);
        if (result.ec != std::errc() || result.ptr != digits + 2)
            return IMAGE_ERROR::UNSUPPORTED;
    }
    memcpy(rgb, parsed, sizeof(parsed));
    return IMAGE_ERROR::NONE;
}
