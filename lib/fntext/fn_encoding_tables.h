#ifndef FN_ENCODING_TABLES_H
#define FN_ENCODING_TABLES_H

#include <cstddef>
#include <cstdint>

namespace fn_encoding_tables {

// A code point and the character code for it; a code above 0xFF is two bytes.
struct CharEntry
{
    char32_t codepoint;
    uint16_t code;
};

// Sorted by code point, one entry per code point.
extern const CharEntry kATASCII[];
extern const size_t kATASCIICount;
extern const CharEntry kApple[];
extern const size_t kAppleCount;
extern const CharEntry kCoco[];
extern const size_t kCocoCount;
extern const CharEntry kMSX[];
extern const size_t kMSXCount;
extern const CharEntry kPETSCII[];
extern const size_t kPETSCIICount;
extern const CharEntry kCP437[];
extern const size_t kCP437Count;

// Apple MouseText glyphs; code is the glyph's index, 0-31.
extern const CharEntry kMouseText[];
extern const size_t kMouseTextCount;

} // namespace fn_encoding_tables

#endif /* FN_ENCODING_TABLES_H */
