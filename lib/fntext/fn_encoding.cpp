#include "fn_encoding.h"

#include "fn_encoding_tables.h"
#include "fn_sanitize.h"

#include <algorithm>
#include <cctype>
#include <optional>
#include <utility>

using fn_encoding_tables::CharEntry;

namespace {

// Apple's enhanced //e 80-column firmware: Ctrl-O inverse, Esc MouseText on,
// then Ctrl-X MouseText off, Ctrl-N normal.
constexpr char kMouseTextOn[] = "\x0F\x1B";
constexpr char kMouseTextOff[] = "\x18\x0E";
constexpr uint8_t kMouseTextBase = 0x40;

constexpr char32_t kLineSeparator = 0x2028;
constexpr char32_t kReplacement = 0xFFFD;

struct Table
{
    const CharEntry *entries;
    size_t count;
};

// The encoding's table; ASCII has none.
Table tableFor(TEXT_ENCODING encoding)
{
    using namespace fn_encoding_tables;
    switch (encoding)
    {
    case TEXT_ENCODING::ATASCII:
        return {kATASCII, kATASCIICount};
    case TEXT_ENCODING::MOUSETEXT:
        return {kApple, kAppleCount};
    case TEXT_ENCODING::COCO:
        return {kCoco, kCocoCount};
    case TEXT_ENCODING::MSX:
        return {kMSX, kMSXCount};
    case TEXT_ENCODING::PETSCII:
        return {kPETSCII, kPETSCIICount};
    case TEXT_ENCODING::CP437:
        return {kCP437, kCP437Count};
    default:
        return {nullptr, 0};
    }
}

const CharEntry *find(const Table &table, char32_t codepoint)
{
    const CharEntry *end = table.entries + table.count;
    const CharEntry *entry = std::lower_bound(
        table.entries, end, codepoint,
        [](const CharEntry &item, char32_t value) { return item.codepoint < value; });
    return entry != end && entry->codepoint == codepoint ? entry : nullptr;
}

class Converter
{
    Table _table;
    Table _mouseText;
    const std::string &_eol;
    std::string _out;
    bool _inMouseText = false;

    void closeMouseText()
    {
        if (_inMouseText)
            _out += kMouseTextOff;
        _inMouseText = false;
    }

    // The character code for codepoint, if the encoding has one.
    std::optional<uint16_t> lookup(char32_t codepoint) const
    {
        if (_table.entries == nullptr)
        {
            // ASCII needs no table: its code is the code point.
            if (codepoint >= 0x20 && codepoint <= 0x7E)
                return static_cast<uint16_t>(codepoint);
            return std::nullopt;
        }
        const CharEntry *entry = find(_table, codepoint);
        if (entry == nullptr)
            return std::nullopt;
        return entry->code;
    }

    void putCode(uint16_t code)
    {
        if (code > 0xFF)
            _out += static_cast<char>(code >> 8);
        _out += static_cast<char>(code & 0xFF);
    }

    // The ASCII spelling of a code point the encoding lacks, as the encoding has it. An
    // encoding with one case only (CoCo has no lowercase) gets the other.
    void putUnmapped(char32_t codepoint)
    {
        for (char ascii : fn_codepoint_to_ascii(codepoint))
        {
            std::optional<uint16_t> code = lookup(static_cast<unsigned char>(ascii));
            if (!code.has_value() && std::isalpha(static_cast<unsigned char>(ascii)))
                code = lookup(static_cast<unsigned char>(ascii) ^ 0x20);
            putCode(code.has_value() ? *code : '?');
        }
    }

public:
    Converter(TEXT_ENCODING encoding, const std::string &eol)
        : _table(tableFor(encoding)), _mouseText{nullptr, 0}, _eol(eol)
    {
        if (encoding == TEXT_ENCODING::MOUSETEXT)
            _mouseText = {fn_encoding_tables::kMouseText, fn_encoding_tables::kMouseTextCount};
    }

    void lineBreak()
    {
        closeMouseText();
        _out += _eol;
    }

    // Bytes that are not text to convert, such as a native EOL, kept as they are.
    void putRaw(const std::string &bytes)
    {
        closeMouseText();
        _out += bytes;
    }

    void put(char32_t codepoint)
    {
        if (codepoint == '\t')
            codepoint = lookup('\t').has_value() ? '\t' : ' ';
        else if (codepoint < 0x20)
            return;

        std::optional<uint16_t> code = lookup(codepoint);
        if (code.has_value())
        {
            closeMouseText();
            putCode(*code);
            return;
        }

        const CharEntry *glyph = _mouseText.entries != nullptr ? find(_mouseText, codepoint) : nullptr;
        if (glyph != nullptr)
        {
            if (!_inMouseText)
                _out += kMouseTextOn;
            _inMouseText = true;
            _out += static_cast<char>(kMouseTextBase + glyph->code);
            return;
        }

        closeMouseText();
        putUnmapped(codepoint);
    }

    std::string finish()
    {
        closeMouseText();
        return std::move(_out);
    }
};

} // namespace

std::string fn_unicode_to_encoding(const std::string &utf8, TEXT_ENCODING encoding,
                                   const std::string &eol)
{
    Converter converter(encoding, eol);

    size_t pos = 0;
    while (pos < utf8.size())
    {
        char32_t codepoint = fn_next_codepoint(utf8, pos);
        if (codepoint == kReplacement)
            continue;

        if (codepoint == '\r')
        {
            if (pos < utf8.size() && utf8[pos] == '\n')
                pos++;
            converter.lineBreak();
        }
        else if (codepoint == '\n' || codepoint == kLineSeparator)
            converter.lineBreak();
        else
            converter.put(codepoint);
    }

    return converter.finish();
}

std::string fn_mixed_to_native(const std::string &text, TEXT_ENCODING encoding)
{
    static const std::string kReplacementUtf8 = "\xEF\xBF\xBD";
    static const std::string kNoEol;
    Converter converter(encoding, kNoEol);

    size_t pos = 0;
    while (pos < text.size())
    {
        size_t start = pos;
        if (static_cast<unsigned char>(text[pos]) < 0x80)
        {
            pos++;
            converter.putRaw(text.substr(start, 1));
            continue;
        }

        char32_t codepoint = fn_next_codepoint(text, pos);
        std::string consumed = text.substr(start, pos - start);
        if (codepoint == kReplacement && consumed != kReplacementUtf8)
            converter.putRaw(consumed);
        else
            converter.put(codepoint);
    }

    return converter.finish();
}
