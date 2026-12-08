#pragma once

#include "global_types.h"

#include <cstddef>
#include <cstdint>
#include <string>

enum class CHARSET : uint8_t
{
    ASCII,
    UTF8,
    ATASCII,
    ATASCII_INTL,
    PETSCII,
};

class Charset
{
public:
    virtual ~Charset() = default;

    // Decodes one character at in[pos] and advances pos by at least one byte.
    // Returns U+FFFD for bytes that have no mapping.
    virtual char32_t decode(const std::string &in, size_t &pos) const = 0;

    // Appends the encoding of codepoint to out.
    virtual success_is_true encode(char32_t codepoint, std::string &out) const = 0;
};

class ASCIICharset : public Charset
{
public:
    char32_t decode(const std::string &in, size_t &pos) const override;
    success_is_true encode(char32_t codepoint, std::string &out) const override;
};

class UTF8Charset : public Charset
{
public:
    char32_t decode(const std::string &in, size_t &pos) const override;
    success_is_true encode(char32_t codepoint, std::string &out) const override;
};

struct CharsetMapping
{
    char32_t codepoint;
    uint8_t length; // 1 or 2
    uint8_t bytes[2];
};

struct CharsetSequence
{
    uint8_t lead;
    uint8_t follow;
    char32_t codepoint;
};

// A charset described by generated tables: a 256-entry byte decode table, a decode table of
// two-byte sequences sorted by (lead, follow), and an encode table sorted by codepoint.
class TableCharset : public Charset
{
public:
    constexpr TableCharset(const char32_t (&to_unicode)[256],
                           const CharsetSequence *sequences, size_t sequence_count,
                           const CharsetMapping *from_unicode, size_t from_unicode_count)
        : _to_unicode(to_unicode), _sequences(sequences), _sequence_count(sequence_count),
          _from_unicode(from_unicode), _from_unicode_count(from_unicode_count)
    {
    }

    char32_t decode(const std::string &in, size_t &pos) const override;
    success_is_true encode(char32_t codepoint, std::string &out) const override;

private:
    const char32_t *_to_unicode;
    const CharsetSequence *_sequences;
    size_t _sequence_count;
    const CharsetMapping *_from_unicode;
    size_t _from_unicode_count;
};

const Charset &charset_for(CHARSET charset);
