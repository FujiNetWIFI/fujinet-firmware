// Meatloaf - A Commodore 64/128 multi-device emulator
// https://github.com/idolpx/meatloaf
// Copyright(C) 2026 James Johnston
//
// Meatloaf is free software : you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// Meatloaf is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with Meatloaf. If not, see <http://www.gnu.org/licenses/>.

#include "dav_util.h"

#include <algorithm>
#include <charconv>
#include <optional>
#include <string_view>

namespace WebDav
{
    static std::optional<size_t> parseNumber(std::string_view digits)
    {
        size_t number = 0;
        const char *end = digits.data() + digits.size();
        auto parsed = std::from_chars(digits.data(), end, number);
        if (parsed.ec != std::errc() || parsed.ptr != end)
            return std::nullopt;
        return number;
    }

    RangeResult parseRange(const std::string &header, size_t size, ByteRange &range)
    {
        constexpr std::string_view UNIT = "bytes=";
        std::string_view spec = header;
        size_t dash = spec.find('-');
        if (!spec.starts_with(UNIT) || dash == std::string_view::npos)
            return RangeResult::WholeFile;

        std::string_view first_text = spec.substr(UNIT.size(), dash - UNIT.size());
        std::string_view last_text = spec.substr(dash + 1);
        auto first = parseNumber(first_text);
        auto last = parseNumber(last_text);

        if (first_text.empty())
        {
            // "-N" is the last N bytes
            if (!last)
                return RangeResult::WholeFile;
            if (*last == 0 || size == 0)
                return RangeResult::Unsatisfiable;
            range = {size - std::min(*last, size), size - 1};
            return RangeResult::Partial;
        }

        // Several ranges, "0-1,5-6", fail here too
        if (!first || (!last && !last_text.empty()) || (last && *last < *first))
            return RangeResult::WholeFile;
        if (*first >= size)
            return RangeResult::Unsatisfiable;
        range = {*first, last ? std::min(*last, size - 1) : size - 1};
        return RangeResult::Partial;
    }

    std::string formatIso8601(time_t when)
    {
        struct tm parts;
#ifdef _WIN32
        gmtime_s(&parts, &when);
#else
        gmtime_r(&when, &parts);
#endif
        char text[32];
        strftime(text, sizeof(text), "%Y-%m-%dT%H:%M:%SZ", &parts);
        return text;
    }
}
