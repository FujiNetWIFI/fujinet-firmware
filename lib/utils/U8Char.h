// Meatloaf - A Commodore 64/128 multi-device emulator
// https://github.com/idolpx/meatloaf
// Copyright(C) 2020 James Johnston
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

#ifndef MEATLOAF_UTILS_U8CHAR
#define MEATLOAF_UTILS_U8CHAR

#include <cstdint>
#include <iostream>
#include <mutex>
#include <string>
#include <unordered_map>

/********************************************************
 * U8Char
 *
 * A minimal wide char implementation that can handle UTF8
 * and convert it to PETSCII
 ********************************************************/

class U8Char {
    static const char16_t utf8map[];
    const char missing = '?';
    void fromUtf8Stream(std::istream* reader);

public:
    char16_t ch;
    U8Char(const uint16_t codepoint): ch(codepoint) {};
    U8Char(std::istream* reader) {
        fromUtf8Stream(reader);
    }
    U8Char(const char petscii) : ch(utf8map[static_cast<uint8_t>(petscii)]) {
    }

    size_t fromCharArray(char* reader);

    std::string toUtf8();
    uint8_t toPetscii();
    size_t toUnicode32(std::string& input_utf8, uint32_t* output_unicode32, size_t max_output_length);
    std::string fromUnicode32(uint32_t* input_unicode32, size_t input_length);
    static std::string toPunycode(std::string utf8String);
    static std::string fromPunycode(std::string punycodeString);
};

#endif /* MEATLOAF_UTILS_U8CHAR */
