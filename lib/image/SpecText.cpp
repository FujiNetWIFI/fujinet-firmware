#include "SpecText.h"

namespace
{
constexpr unsigned char kAtariEOL = 0x9B;
constexpr int kMaxIntegerDigits = 9;

bool is_blank(char chr)
{
    const unsigned char code = static_cast<unsigned char>(chr);
    return chr == ' ' || chr == '\t' || chr == '\r' || chr == '\n' || code == kAtariEOL;
}

char lower_ascii(char chr)
{ return chr >= 'A' && chr <= 'Z' ? static_cast<char>(chr - 'A' + 'a') : chr; }

int hex_value(char chr)
{
    if (chr >= '0' && chr <= '9')
        return chr - '0';
    chr = lower_ascii(chr);
    return chr >= 'a' && chr <= 'f' ? chr - 'a' + 10 : -1;
}
} // namespace

std::string_view trim_blanks(std::string_view text)
{
    while (!text.empty() && is_blank(text.front()))
        text.remove_prefix(1);
    while (!text.empty() && is_blank(text.back()))
        text.remove_suffix(1);
    return text;
}

std::string_view take_until(std::string_view &rest, char separator)
{
    const size_t stop = rest.find(separator);
    std::string_view part = rest.substr(0, stop);
    rest = stop == std::string_view::npos ? std::string_view() : rest.substr(stop + 1);
    return trim_blanks(part);
}

IMAGE_ERROR split_arguments(std::string_view text, ArgumentList &list)
{
    list.count = 0;
    std::string_view rest = text;
    for (;;)
    {
        if (list.count == kMaxSpecArguments)
            return IMAGE_ERROR::UNSUPPORTED;
        const bool last = rest.find(',') == std::string_view::npos;
        list.items[list.count++] = take_until(rest, ',');
        if (last)
            return IMAGE_ERROR::NONE;
    }
}

bool matches_name(std::string_view text, std::string_view lowerName)
{
    text = trim_blanks(text);
    if (text.size() != lowerName.size())
        return false;
    for (size_t idx = 0; idx < text.size(); idx++)
    {
        if (lower_ascii(text[idx]) != lowerName[idx])
            return false;
    }
    return true;
}

IMAGE_ERROR parse_integer(std::string_view text, int minimum, int maximum, int &value)
{
    text = trim_blanks(text);
    if (text.empty() || text.size() > kMaxIntegerDigits)
        return IMAGE_ERROR::UNSUPPORTED;
    int parsed = 0;
    for (char digit : text)
    {
        if (digit < '0' || digit > '9')
            return IMAGE_ERROR::UNSUPPORTED;
        parsed = parsed * 10 + (digit - '0');
    }
    if (parsed < minimum || parsed > maximum)
        return IMAGE_ERROR::UNSUPPORTED;
    value = parsed;
    return IMAGE_ERROR::NONE;
}

IMAGE_ERROR parse_hex_color(std::string_view text, uint8_t rgb[3])
{
    text = trim_blanks(text);
    if (text.size() != 6)
        return IMAGE_ERROR::UNSUPPORTED;
    uint8_t parsed[3];
    for (int chan = 0; chan < 3; chan++)
    {
        const int high = hex_value(text[chan * 2]);
        const int low = hex_value(text[chan * 2 + 1]);
        if (high < 0 || low < 0)
            return IMAGE_ERROR::UNSUPPORTED;
        parsed[chan] = static_cast<uint8_t>(high * 16 + low);
    }
    for (int chan = 0; chan < 3; chan++)
        rgb[chan] = parsed[chan];
    return IMAGE_ERROR::NONE;
}
