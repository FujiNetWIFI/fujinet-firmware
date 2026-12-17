#include "string_view_utils.h"

#include <algorithm>
#include <cctype>

namespace mstr
{
std::string_view trimmed(std::string_view text, std::string_view blanks)
{
    const size_t first = text.find_first_not_of(blanks);
    if (first == std::string_view::npos)
        return {};
    return text.substr(first, text.find_last_not_of(blanks) - first + 1);
}

std::string_view takeUntil(std::string_view &rest, char separator)
{
    const size_t stop = rest.find(separator);
    const std::string_view part = rest.substr(0, stop);
    rest = stop == std::string_view::npos ? std::string_view() : rest.substr(stop + 1);
    return part;
}

bool equals(std::string_view left, std::string_view right, bool case_sensitive)
{
    if (case_sensitive)
        return left == right;
    return std::equal(left.begin(), left.end(), right.begin(), right.end(),
                      [](unsigned char chr1, unsigned char chr2) {
                          return std::tolower(chr1) == std::tolower(chr2);
                      });
}

bool isNumeric(std::string_view text)
{
    return std::all_of(text.begin(), text.end(),
                       [](unsigned char chr) { return std::isdigit(chr) != 0; });
}
} // namespace mstr
