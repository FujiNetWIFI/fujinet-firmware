#ifndef STRING_VIEW_UTILS_H
#define STRING_VIEW_UTILS_H

#include <string_view>

// The mstr:: helpers for text that is only looked at: nothing here allocates, and a returned
// view points into the one passed in.
namespace mstr
{
// Without the blanks at either end.
std::string_view trimmed(std::string_view text, std::string_view blanks = " \t\r\n\v\f");

// The text before the first separator; rest becomes what follows it.
std::string_view takeUntil(std::string_view &rest, char separator);

bool equals(std::string_view left, std::string_view right, bool case_sensitive = true);

// Decimal digits only; true for empty text, like the std::string version.
bool isNumeric(std::string_view text);
} // namespace mstr

#endif // STRING_VIEW_UTILS_H
