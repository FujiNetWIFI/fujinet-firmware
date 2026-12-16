#ifndef SPEC_TEXT_H
#define SPEC_TEXT_H

#include "ImageError.h"

#include <cstdint>
#include <string_view>

// The most arguments one item can have: 16 palette colors, and one more to notice the excess.
constexpr int kMaxSpecArguments = 17;

// The comma separated arguments of one item; empty ones are kept.
struct ArgumentList
{
    std::string_view items[kMaxSpecArguments];
    int count = 0;
};

// Without the blanks at either end: space, tab, CR, LF and the Atari end of line, 0x9B.
std::string_view trim_blanks(std::string_view text);

// The trimmed text before the first separator; rest is what follows it.
std::string_view take_until(std::string_view &rest, char separator);

// Splits the text after an item's "=". No "=" at all is no arguments, "=" and nothing is one
// empty argument.
IMAGE_ERROR split_arguments(std::string_view text, ArgumentList &list);

// The trimmed text equals the lower case name, ignoring case.
bool matches_name(std::string_view text, std::string_view lowerName);

// Decimal digits only, in minimum to maximum.
IMAGE_ERROR parse_integer(std::string_view text, int minimum, int maximum, int &value);

// Six hex digits, red first.
IMAGE_ERROR parse_hex_color(std::string_view text, uint8_t rgb[3]);

#endif // SPEC_TEXT_H
