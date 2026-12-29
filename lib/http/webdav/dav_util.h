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

#pragma once

#include <cstddef>
#include <ctime>
#include <string>

// WebDAV helpers that need no ESP-IDF, host-tested by tests/WebDavUtilTests.cpp.

namespace WebDav
{
    struct ByteRange
    {
        size_t first;
        size_t last; // inclusive
    };

    enum class RangeResult
    {
        WholeFile, // no range, or one a server may ignore
        Partial,
        Unsatisfiable,
    };

    // Reads a Range header for a file of this size, filling range for Partial
    RangeResult parseRange(const std::string &header, size_t size, ByteRange &range);

    // UTC, as "2026-11-28T13:33:57Z"
    std::string formatISO8601(time_t when);
}
