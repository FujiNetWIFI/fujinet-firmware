#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include "charset/charset.h"
#include "charset/transcoder.h"
#include "fntext/fn_sanitize.h"
#include "utils/U8Char.h"

#include <string>
#include <vector>

static const CHARSET TABLE_CHARSETS[] = {
    CHARSET::ATASCII,
    CHARSET::ATASCII_INTL,
    CHARSET::PETSCII,
};

static char32_t decode_one(const Charset &charset, const std::string &in)
{
    size_t pos = 0;
    return charset.decode(in, pos);
}

static std::string bytes(std::initializer_list<int> values)
{
    std::string out;
    for (int value : values)
        out.push_back(static_cast<char>(value));
    return out;
}

TEST_CASE("table charsets round-trip every mapped codepoint")
{
    for (CHARSET which : TABLE_CHARSETS)
    {
        const Charset &charset = charset_for(which);
        for (int code = 0; code < 256; code++)
        {
            std::string in(1, static_cast<char>(code));
            char32_t codepoint = decode_one(charset, in);
            if (codepoint == 0xFFFD)
                continue;

            std::string encoded;
            if (charset.encode(codepoint, encoded).is_error())
                continue; // decode-only alias
            if (which == CHARSET::PETSCII && codepoint == '\n')
                continue; // LF encodes as CR

            // Compare codepoints: ATASCII inverse video decodes like its normal-video twin.
            CHECK_MESSAGE(decode_one(charset, encoded) == codepoint,
                          "charset ", static_cast<int>(which), " byte ", code);
        }
    }
}

TEST_CASE("charset_for returns a working charset for every CHARSET")
{
    const CHARSET all[] = {CHARSET::ASCII,   CHARSET::UTF8,    CHARSET::ATASCII,
                           CHARSET::ATASCII_INTL, CHARSET::PETSCII};
    for (CHARSET which : all)
    {
        const Charset &charset = charset_for(which);
        std::string out;
        CHECK(charset.encode('A', out).is_success());
        CHECK(decode_one(charset, out) == 'A');
    }
}

TEST_CASE("ASCII charset")
{
    const Charset &ascii = charset_for(CHARSET::ASCII);
    CHECK(decode_one(ascii, "A") == 'A');
    CHECK(decode_one(ascii, bytes({0x80})) == 0xFFFD);

    std::string out;
    CHECK(ascii.encode(0x7F, out).is_success());
    CHECK(ascii.encode(0x80, out).is_error());
    CHECK(out == "\x7F");
}

TEST_CASE("UTF8 charset")
{
    const Charset &utf8 = charset_for(CHARSET::UTF8);

    SUBCASE("decode valid sequences")
    {
        CHECK(decode_one(utf8, "A") == 'A');
        CHECK(decode_one(utf8, "\xC3\xA9") == 0xE9);
        CHECK(decode_one(utf8, "\xE2\x94\x9C") == 0x251C);
        CHECK(decode_one(utf8, "\xF0\x9F\x98\x80") == 0x1F600);
        CHECK(decode_one(utf8, std::string(1, '\0')) == 0);
    }

    SUBCASE("decode advances by the sequence length")
    {
        std::string in = "\xC3\xA9X";
        size_t pos = 0;
        CHECK(utf8.decode(in, pos) == 0xE9);
        CHECK(pos == 2);
        CHECK(utf8.decode(in, pos) == 'X');
        CHECK(pos == 3);
    }

    SUBCASE("invalid input yields U+FFFD and consumes one byte")
    {
        const std::string invalid[] = {
            "\xFF",             // invalid lead byte
            "\x80",             // stray continuation
            "\xE2\x94",         // truncated
            "\xC0\x80",         // overlong NUL
            "\xE0\x80\x80",     // overlong
            "\xED\xA0\x80",     // surrogate U+D800
            "\xF4\x90\x80\x80", // above U+10FFFF
            "\xC3\x28",         // bad continuation
        };
        for (const std::string &in : invalid)
        {
            size_t pos = 0;
            CHECK(utf8.decode(in, pos) == 0xFFFD);
            CHECK(pos == 1);
        }
    }

    SUBCASE("encode")
    {
        std::string out;
        CHECK(utf8.encode(0, out).is_success());
        CHECK(out == std::string(1, '\0'));

        out.clear();
        CHECK(utf8.encode(0x7F, out).is_success());
        CHECK(utf8.encode(0xE9, out).is_success());
        CHECK(utf8.encode(0x251C, out).is_success());
        CHECK(utf8.encode(0x1F600, out).is_success());
        CHECK(out == "\x7F\xC3\xA9\xE2\x94\x9C\xF0\x9F\x98\x80");

        out.clear();
        CHECK(utf8.encode(0xD800, out).is_error());
        CHECK(utf8.encode(0xDFFF, out).is_error());
        CHECK(utf8.encode(0x110000, out).is_error());
        CHECK(out.empty());
    }
}

TEST_CASE("Transcoder")
{
    SUBCASE("UTF8 to ATASCII")
    {
        Transcoder transcoder(CHARSET::UTF8, CHARSET::ATASCII);
        CHECK(transcoder.transcode("\xE2\x94\x9C") == bytes({0x01}));
        CHECK(transcoder.transcode("\n") == bytes({0x9B}));
        CHECK(transcoder.transcode("Hi") == "Hi");
    }

    SUBCASE("ATASCII to UTF8")
    {
        Transcoder transcoder(CHARSET::ATASCII, CHARSET::UTF8);
        CHECK(transcoder.transcode(bytes({0x81})) == "\xE2\x94\x9C");
        CHECK(transcoder.transcode(bytes({0x9B})) == "\n");
    }

    SUBCASE("UTF8 to ATASCII_INTL")
    {
        Transcoder transcoder(CHARSET::UTF8, CHARSET::ATASCII_INTL, FALLBACK::FAIL);
        CHECK(transcoder.transcode("\xC3\xA4") == bytes({0x0B}));
    }

    SUBCASE("fallbacks for a character the target lacks")
    {
        const std::string a_umlaut = "\xC3\xA4";
        std::string out;

        CHECK(Transcoder(CHARSET::UTF8, CHARSET::ATASCII, FALLBACK::TRANSLIT)
                  .transcode(a_umlaut) == "a");
        CHECK(Transcoder(CHARSET::UTF8, CHARSET::ATASCII, FALLBACK::REPLACE)
                  .transcode(a_umlaut) == "?");
        CHECK(Transcoder(CHARSET::UTF8, CHARSET::ATASCII, FALLBACK::SKIP)
                  .transcode(a_umlaut).empty());
        CHECK(Transcoder(CHARSET::UTF8, CHARSET::ATASCII, FALLBACK::FAIL)
                  .transcode(a_umlaut, out).is_error());
    }

    SUBCASE("TRANSLIT expands to several characters")
    {
        Transcoder transcoder(CHARSET::UTF8, CHARSET::ASCII);
        CHECK(transcoder.transcode("\xC3\x9F") == "ss");
    }

    SUBCASE("TRANSLIT falls back to '?' when nothing transliterates")
    {
        Transcoder transcoder(CHARSET::UTF8, CHARSET::ASCII);
        CHECK(transcoder.transcode("\xE2\x94\x9C") == "?");
    }

    SUBCASE("FAIL keeps what was converted before the failure")
    {
        Transcoder transcoder(CHARSET::UTF8, CHARSET::ASCII, FALLBACK::FAIL);
        std::string out;
        CHECK(transcoder.transcode("ab\xC3\xA4" "cd", out).is_error());
        CHECK(out == "ab");
        CHECK(transcoder.transcode("ab\xC3\xA4" "cd") == "ab");
    }

    SUBCASE("invalid UTF8 input is treated as unmappable")
    {
        const std::string in = "a\xFF" "b";
        CHECK(Transcoder(CHARSET::UTF8, CHARSET::ASCII, FALLBACK::TRANSLIT).transcode(in) ==
              "a?b");
        CHECK(Transcoder(CHARSET::UTF8, CHARSET::ASCII, FALLBACK::REPLACE).transcode(in) ==
              "a?b");
        CHECK(Transcoder(CHARSET::UTF8, CHARSET::ASCII, FALLBACK::SKIP).transcode(in) == "ab");

        std::string out;
        CHECK(Transcoder(CHARSET::UTF8, CHARSET::ASCII, FALLBACK::FAIL)
                  .transcode(in, out).is_error());
        CHECK(out == "a");
    }

    SUBCASE("empty input")
    {
        std::string out;
        CHECK(Transcoder(CHARSET::UTF8, CHARSET::ATASCII, FALLBACK::FAIL)
                  .transcode("", out).is_success());
        CHECK(out.empty());
    }
}

// Gates the later move of the Atari international remap onto Transcoder.
TEST_CASE("UTF8 to ATASCII_INTL matches fn_remap_atari_international")
{
    const std::vector<std::string> letters = {
        "á", "ù", "Ñ", "É", "ç", "ô", "ò", "ì", "£", "ï", "ü", "ä", "Ö", "ú",
        "ó", "ö", "Ü", "â", "û", "î", "é", "è", "ñ", "ê", "å", "à", "Å", "¡", "Ä",
    };
    Transcoder transcoder(CHARSET::UTF8, CHARSET::ATASCII_INTL, FALLBACK::FAIL);

    for (const std::string &letter : letters)
    {
        std::string expected = fn_remap_atari_international(letter);
        // The remap table stores C strings, so "á" (code 0x00) comes back empty.
        if (letter == "á")
        {
            CHECK(expected.empty());
            expected = bytes({0x00});
        }
        REQUIRE_MESSAGE(expected.size() == 1, letter);

        std::string actual;
        CHECK_MESSAGE(transcoder.transcode(letter, actual).is_success(), letter);
        CHECK_MESSAGE(actual == expected, letter);
    }
}

TEST_CASE("PETSCII matches U8Char apart from control and Latin-1 pass-through")
{
    const Charset &petscii = charset_for(CHARSET::PETSCII);
    for (int code = 0; code < 256; code++)
    {
        CHECK_MESSAGE(decode_one(petscii, std::string(1, static_cast<char>(code))) ==
                          static_cast<char32_t>(U8Char(static_cast<char>(code)).ch),
                      "byte ", code);
    }

    // U8Char cannot represent surrogates in UTF-8 input, so they are skipped.
    Transcoder transcoder(CHARSET::UTF8, CHARSET::PETSCII, FALLBACK::REPLACE);
    UTF8Charset utf8;
    for (uint32_t codepoint = 0; codepoint <= 0xFFFF; codepoint++)
    {
        if (codepoint >= 0xD800 && codepoint <= 0xDFFF)
            continue;
        std::string in;
        REQUIRE(utf8.encode(codepoint, in).is_success());
        std::string out = transcoder.transcode(in);
        REQUIRE(out.size() == 1);
        // U8Char passes these through as PETSCII graphics, color codes and cursor moves; the
        // table leaves them unmapped, so REPLACE gives '?'.
        bool control = codepoint < 0x20;
        bool unmapped = (control || (codepoint >= 0x80 && codepoint <= 0xFF)) &&
                        codepoint != 0xA0 && codepoint != '\n' && codepoint != '\r';
        uint8_t expected = unmapped ? '?' : U8Char(static_cast<uint16_t>(codepoint)).toPetscii();
        if (codepoint == '\n')
            expected = 0x0D;
        CHECK_MESSAGE(static_cast<uint8_t>(out[0]) == expected, "codepoint ", codepoint);
    }

    CHECK(Transcoder(CHARSET::UTF8, CHARSET::PETSCII).transcode("\xC2\xBD") == "1/2");
    CHECK(Transcoder(CHARSET::UTF8, CHARSET::PETSCII).transcode("\n\r") == bytes({0x0D, 0x0D}));
}

// Copied from AtasciiToStandardUnicode in lib/printer-emulator/html_printer.cpp (0 = identity).
static const int HTML_PRINTER_ATASCII[128] = {
    9829, 9500, 9621, 9496, 9508, 9488, 9585, 9586, 9698, 9623, 9699, 9629, 9624, 9620, 9601, 9622,
    9827, 9484, 9472, 9532, 11044, 9604, 9615, 9516, 9524, 9612, 9492, 8455, 8593, 8595, 8592, 8594,
    0, 0, 0, 0, 0, 0, 38, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 60, 0, 62, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    9830, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 9824, 9475, 8598, 9658, 9668,
};

TEST_CASE("ATASCII matches the HTML printer table")
{
    const Charset &atascii = charset_for(CHARSET::ATASCII);
    for (int code = 0; code < 128; code++)
    {
        char32_t expected = HTML_PRINTER_ATASCII[code] ? HTML_PRINTER_ATASCII[code] : code;
        CHECK_MESSAGE(decode_one(atascii, std::string(1, static_cast<char>(code))) == expected,
                      "byte ", code);
        // Inverse video decodes the same, except 0x9B, which is end-of-line.
        char32_t inverse = decode_one(atascii, std::string(1, static_cast<char>(code | 0x80)));
        CHECK_MESSAGE(inverse == (code == 0x1B ? 0x0A : expected), "byte ", code | 0x80);
    }
}

static bool is_normal_command_byte(uint8_t byte)
{
    return (byte >= 0x1B && byte <= 0x1F) || (byte >= 0x7D && byte <= 0x7F);
}

static bool is_command_byte(uint8_t byte)
{
    return is_normal_command_byte(byte) || (byte >= 0x9C && byte <= 0x9F) || byte >= 0xFD;
}

TEST_CASE("ATASCII escapes screen-editor command glyphs")
{
    for (CHARSET which : {CHARSET::ATASCII, CHARSET::ATASCII_INTL})
    {
        const Charset &charset = charset_for(which);

        for (int code = 0; code < 256; code++)
        {
            std::string encoded;
            char32_t codepoint = decode_one(charset, std::string(1, static_cast<char>(code)));
            if (charset.encode(codepoint, encoded).is_error())
                continue;
            if (encoded.size() == 1)
                CHECK_MESSAGE(!is_command_byte(static_cast<uint8_t>(encoded[0])),
                              "charset ", static_cast<int>(which), " byte ", code);
            else
            {
                REQUIRE(encoded.size() == 2);
                CHECK_MESSAGE((encoded[0] == 0x1B &&
                               is_normal_command_byte(static_cast<uint8_t>(encoded[1]))),
                              "charset ", static_cast<int>(which), " byte ", code);
            }
        }

        const std::string arrows = "\xE2\x86\x90\xE2\x86\x91\xE2\x86\x92\xE2\x86\x93";
        const std::string escaped = bytes({0x1B, 0x1E, 0x1B, 0x1C, 0x1B, 0x1F, 0x1B, 0x1D});
        CHECK(Transcoder(CHARSET::UTF8, which).transcode(arrows) == escaped);
        CHECK(Transcoder(which, CHARSET::UTF8).transcode(escaped) == arrows);

        size_t pos = 0;
        CHECK(charset.decode(bytes({0x1B, 0x9C}), pos) == 0x2191);
        CHECK(pos == 2);

        pos = 0;
        const std::string escape_then_a = bytes({0x1B, 'A'});
        CHECK(charset.decode(escape_then_a, pos) == 0x2107);
        CHECK(pos == 1);
        CHECK(charset.decode(escape_then_a, pos) == 'A');

        pos = 0;
        CHECK(charset.decode(bytes({0x1B}), pos) == 0x2107);
        CHECK(pos == 1);
    }
}
