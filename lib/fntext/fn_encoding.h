/**
 * Unicode (UTF-8) text to a retro platform's text encoding. Free of any bus,
 * parser or protocol dependency so it can be unit tested on its own.
 */

#ifndef FN_ENCODING_H
#define FN_ENCODING_H

#include <cstdint>
#include <string>

// NET_TRANSFORM's aux2 for the TEXT mode: the encoding to convert to.
enum class TEXT_ENCODING : uint8_t {
    NATIVE = 0, // the platform's own; a caller resolves it before converting
    ASCII = 1,
    ATASCII = 2,
    MOUSETEXT = 3, // Apple II, with MouseText glyphs for an enhanced //e's 80-column firmware
    COCO = 4,
    MSX = 5,
    PETSCII = 6,
    CP437 = 7, // IBM PC
};

/**
 * Convert UTF-8 text to encoding. Each line break (CRLF, CR, LF, U+2028) becomes
 * eol, a tab becomes the encoding's tab or a space, other control characters and
 * invalid UTF-8 are dropped, and a character the encoding lacks is transliterated
 * to ASCII (fn_utf8_to_ascii) or becomes '?'. NATIVE is treated as ASCII.
 */
std::string fn_unicode_to_encoding(const std::string &utf8, TEXT_ENCODING encoding,
                                   const std::string &eol);

/**
 * Convert the non-ASCII UTF-8 characters in text, which may also hold native bytes
 * (an Atari EOL, say) and line breaks, to encoding. ASCII and bytes that are not
 * valid UTF-8 are kept as they are; a character the encoding lacks is handled as
 * fn_unicode_to_encoding does. NATIVE is treated as ASCII.
 */
std::string fn_mixed_to_native(const std::string &text, TEXT_ENCODING encoding);

#endif /* FN_ENCODING_H */
