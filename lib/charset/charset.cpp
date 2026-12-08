#include "charset.h"

#include "charset_tables.h"

#include <algorithm>
#include <array>
#include <utility>

static constexpr char32_t REPLACEMENT_CHAR = 0xFFFD;

static bool is_continuation(const std::string &in, size_t idx)
{
    return (static_cast<uint8_t>(in[idx]) & 0xC0) == 0x80;
}

char32_t ASCIICharset::decode(const std::string &in, size_t &pos) const
{
    if (pos >= in.size())
    {
        pos = in.size();
        return REPLACEMENT_CHAR;
    }
    uint8_t byte = static_cast<uint8_t>(in[pos++]);
    return byte < 0x80 ? byte : REPLACEMENT_CHAR;
}

success_is_true ASCIICharset::encode(char32_t codepoint, std::string &out) const
{
    if (codepoint >= 0x80)
        RETURN_ERROR_AS_FALSE();
    out.push_back(static_cast<char>(codepoint));
    RETURN_SUCCESS_AS_TRUE();
}

// Invalid input consumes one byte so a caller looping on this always makes progress.
char32_t UTF8Charset::decode(const std::string &in, size_t &pos) const
{
    if (pos >= in.size())
    {
        pos = in.size();
        return REPLACEMENT_CHAR;
    }

    size_t start = pos++;
    uint8_t lead = static_cast<uint8_t>(in[start]);
    if (lead < 0x80)
        return lead;

    size_t length;
    char32_t codepoint;
    char32_t minimum;
    if ((lead & 0xE0) == 0xC0)
    {
        length = 2;
        codepoint = lead & 0x1F;
        minimum = 0x80;
    }
    else if ((lead & 0xF0) == 0xE0)
    {
        length = 3;
        codepoint = lead & 0x0F;
        minimum = 0x800;
    }
    else if ((lead & 0xF8) == 0xF0)
    {
        length = 4;
        codepoint = lead & 0x07;
        minimum = 0x10000;
    }
    else
        return REPLACEMENT_CHAR;

    if (in.size() - start < length)
        return REPLACEMENT_CHAR;
    for (size_t idx = 1; idx < length; idx++)
    {
        if (!is_continuation(in, start + idx))
            return REPLACEMENT_CHAR;
        codepoint = (codepoint << 6) | (static_cast<uint8_t>(in[start + idx]) & 0x3F);
    }

    if (codepoint < minimum || codepoint > 0x10FFFF ||
        (codepoint >= 0xD800 && codepoint <= 0xDFFF))
        return REPLACEMENT_CHAR;

    pos = start + length;
    return codepoint;
}

success_is_true UTF8Charset::encode(char32_t codepoint, std::string &out) const
{
    if (codepoint > 0x10FFFF || (codepoint >= 0xD800 && codepoint <= 0xDFFF))
        RETURN_ERROR_AS_FALSE();

    if (codepoint < 0x80)
    {
        out.push_back(static_cast<char>(codepoint));
    }
    else if (codepoint < 0x800)
    {
        out.push_back(static_cast<char>(0xC0 | (codepoint >> 6)));
        out.push_back(static_cast<char>(0x80 | (codepoint & 0x3F)));
    }
    else if (codepoint < 0x10000)
    {
        out.push_back(static_cast<char>(0xE0 | (codepoint >> 12)));
        out.push_back(static_cast<char>(0x80 | ((codepoint >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (codepoint & 0x3F)));
    }
    else
    {
        out.push_back(static_cast<char>(0xF0 | (codepoint >> 18)));
        out.push_back(static_cast<char>(0x80 | ((codepoint >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((codepoint >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (codepoint & 0x3F)));
    }
    RETURN_SUCCESS_AS_TRUE();
}

char32_t TableCharset::decode(const std::string &in, size_t &pos) const
{
    if (pos >= in.size())
    {
        pos = in.size();
        return REPLACEMENT_CHAR;
    }
    if (pos + 1 < in.size())
    {
        uint8_t lead = static_cast<uint8_t>(in[pos]);
        uint8_t follow = static_cast<uint8_t>(in[pos + 1]);
        const CharsetSequence *end = _sequences + _sequence_count;
        const CharsetSequence *found = std::lower_bound(
            _sequences, end, std::make_pair(lead, follow),
            [](const CharsetSequence &sequence, const std::pair<uint8_t, uint8_t> &key)
            { return std::make_pair(sequence.lead, sequence.follow) < key; });
        if (found != end && found->lead == lead && found->follow == follow)
        {
            pos += 2;
            return found->codepoint;
        }
    }
    return _to_unicode[static_cast<uint8_t>(in[pos++])];
}

success_is_true TableCharset::encode(char32_t codepoint, std::string &out) const
{
    const CharsetMapping *end = _from_unicode + _from_unicode_count;
    const CharsetMapping *found = std::lower_bound(
        _from_unicode, end, codepoint,
        [](const CharsetMapping &mapping, char32_t value)
        { return mapping.codepoint < value; });
    if (found == end || found->codepoint != codepoint)
        RETURN_ERROR_AS_FALSE();
    out.append(reinterpret_cast<const char *>(found->bytes), found->length);
    RETURN_SUCCESS_AS_TRUE();
}

static const ASCIICharset ASCII_CHARSET;
static const UTF8Charset UTF8_CHARSET;
static const TableCharset ATASCII_CHARSET(ATASCII_TO_UNICODE, ATASCII_SEQUENCES,
                                          ATASCII_SEQUENCES_COUNT, ATASCII_FROM_UNICODE,
                                          ATASCII_FROM_UNICODE_COUNT);
static const TableCharset ATASCII_INTL_CHARSET(ATASCII_INTL_TO_UNICODE,
                                               ATASCII_INTL_SEQUENCES,
                                               ATASCII_INTL_SEQUENCES_COUNT,
                                               ATASCII_INTL_FROM_UNICODE,
                                               ATASCII_INTL_FROM_UNICODE_COUNT);
static const TableCharset PETSCII_CHARSET(PETSCII_TO_UNICODE, PETSCII_SEQUENCES,
                                          PETSCII_SEQUENCES_COUNT, PETSCII_FROM_UNICODE,
                                          PETSCII_FROM_UNICODE_COUNT);

// Indexed by CHARSET; keep in the same order as the enum.
static const std::array<const Charset *, 5> REGISTRY = {
    &ASCII_CHARSET, &UTF8_CHARSET,   &ATASCII_CHARSET,
    &ATASCII_INTL_CHARSET, &PETSCII_CHARSET,
};
static_assert(std::tuple_size_v<decltype(REGISTRY)> ==
              static_cast<size_t>(CHARSET::PETSCII) + 1);

const Charset &charset_for(CHARSET charset)
{
    return *REGISTRY[static_cast<size_t>(charset)];
}
