#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include "macroman.h"

#include <cstring>
#include <string>

static std::string convert(const char *src)
{
    char out[64];
    REQUIRE(afp_macroman_to_utf8(src, out, sizeof(out)) == 0);
    return out;
}

TEST_CASE("ASCII passes through unchanged")
{
    CHECK(convert("Shared Files 01") == "Shared Files 01");
    CHECK(convert("") == "");
}

TEST_CASE("two-byte characters")
{
    CHECK(convert("Caf\x8e") == "Caf\xc3\xa9");        // e acute
    CHECK(convert("\x80") == "\xc3\x84");              // A diaeresis, first of the table
    CHECK(convert("\xca") == "\xc2\xa0");              // no-break space
    CHECK(convert("\xff") == "\xcb\x87");              // caron, last of the table
}

TEST_CASE("three-byte characters")
{
    CHECK(convert("\xa5") == "\xe2\x80\xa2");          // bullet
    CHECK(convert("\xdb") == "\xe2\x82\xac");          // euro sign
    CHECK(convert("\xf0") == "\xef\xa3\xbf");          // Apple logo, private use
    CHECK(convert("\xaa") == "\xe2\x84\xa2");          // trade mark
}

TEST_CASE("a mixed name")
{
    CHECK(convert("Andr\x8e\xd5s Mac") == "Andr\xc3\xa9\xe2\x80\x99s Mac");
}

TEST_CASE("a destination that is too small stops on a character boundary")
{
    char out[5];
    std::memset(out, 'x', sizeof(out));
    // "ab" + bullet needs 2 + 3 + NUL = 6 bytes.
    CHECK(afp_macroman_to_utf8("ab\xa5", out, sizeof(out)) == -1);
    CHECK(std::string(out) == "ab");
}

TEST_CASE("an exact fit succeeds")
{
    char out[6];
    CHECK(afp_macroman_to_utf8("ab\xa5", out, sizeof(out)) == 0);
    CHECK(std::string(out) == "ab\xe2\x80\xa2");
}

TEST_CASE("a zero-length destination is reported and left untouched")
{
    char out[1] = {'x'};
    CHECK(afp_macroman_to_utf8("a", out, 0) == -1);
    CHECK(out[0] == 'x');
}

TEST_CASE("every MacRoman character survives the way there and back")
{
    for (int code = 1; code < 256; code++)
    {
        CAPTURE(code);
        const char name[2] = {static_cast<char>(code), '\0'};
        char back[2];
        CHECK(afp_utf8_to_macroman(convert(name).c_str(), back, sizeof(back)) == 0);
        CHECK(std::strcmp(back, name) == 0);
    }
}

TEST_CASE("text MacRoman cannot hold is refused, leaving nothing")
{
    // A kanji, an emoji, a stray byte, a character cut short, a long "/".
    for (const char *src : {"a\xe6\x97\xa5", "a\xf0\x9f\x92\xbe", "a\xff", "a\xc3", "a\xc0\xaf"})
    {
        CAPTURE(src);
        char out[8] = "before";
        CHECK(afp_utf8_to_macroman(src, out, sizeof(out)) == -1);
        CHECK(std::strcmp(out, "") == 0);
    }
}

TEST_CASE("a MacRoman destination that is too small is refused")
{
    char out[3] = {'x', 'x', 'x'};
    CHECK(afp_utf8_to_macroman("abc", out, sizeof(out)) == -1);
    CHECK(out[0] == '\0');
    CHECK(afp_utf8_to_macroman("ab", out, sizeof(out)) == 0);
    CHECK(std::string(out) == "ab");
    CHECK(afp_utf8_to_macroman("", out, 0) == -1);
    CHECK(std::string(out) == "ab");
}
