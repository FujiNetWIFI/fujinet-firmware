#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include "fn_encoding.h"

namespace {

// Expected bytes below come from the mapping files named in fn_encoding_tables.cpp.
std::string convert(const std::string &text, TEXT_ENCODING encoding, const std::string &eol = "\n")
{
    return fn_unicode_to_encoding(text, encoding, eol);
}

const std::string kBoxHorizontal = "\xE2\x94\x80"; // U+2500
const std::string kLowerHalfBlock = "\xE2\x96\x84"; // U+2584
const std::string kRightArrow = "\xE2\x86\x92";    // U+2192
const std::string kEAcute = "\xC3\xA9";             // U+00E9
const std::string kLineSeparator = "\xE2\x80\xA8";  // U+2028

} // namespace

TEST_CASE("plain ASCII passes through every encoding")
{
    const std::string text = "Hello, World 123!";

    CHECK(convert(text, TEXT_ENCODING::ASCII) == text);
    CHECK(convert(text, TEXT_ENCODING::ATASCII) == text);
    CHECK(convert(text, TEXT_ENCODING::MOUSETEXT) == text);
    CHECK(convert(text, TEXT_ENCODING::MSX) == text);
    CHECK(convert(text, TEXT_ENCODING::CP437) == text);
}

TEST_CASE("NATIVE is treated as ASCII")
{
    CHECK(convert("abc" + kEAcute, TEXT_ENCODING::NATIVE) == "abce");
}

TEST_CASE("ATASCII maps box drawing to its graphics codes")
{
    CHECK(convert(kBoxHorizontal, TEXT_ENCODING::ATASCII) == "\x12");
}

TEST_CASE("MSX maps box drawing to two-byte codes")
{
    CHECK(convert(kBoxHorizontal, TEXT_ENCODING::MSX) == std::string("\x01\x57", 2));
}

TEST_CASE("CoCo maps a block to its semigraphics code")
{
    CHECK(convert(kLowerHalfBlock, TEXT_ENCODING::COCO) == "\x83");
}

TEST_CASE("CoCo has no lowercase, so letters come out in the other case")
{
    CHECK(convert("Hi", TEXT_ENCODING::COCO) == "HI");
}

TEST_CASE("PETSCII maps box drawing and keeps the lowest code of a duplicate")
{
    CHECK(convert(kBoxHorizontal, TEXT_ENCODING::PETSCII) == "\x60");
    CHECK(convert("aA", TEXT_ENCODING::PETSCII) == "\x41\x61");
}

TEST_CASE("CP437 maps accents and box drawing to the IBM PC codes")
{
    CHECK(convert(kEAcute + kBoxHorizontal, TEXT_ENCODING::CP437) == "\x82\xC4");
    CHECK(convert("a\tb", TEXT_ENCODING::CP437) == "a\tb");
}

TEST_CASE("MouseText glyphs sit inside one escape wrapper")
{
    const std::string on = "\x0F\x1B";
    const std::string off = "\x18\x0E";

    CHECK(convert(kBoxHorizontal, TEXT_ENCODING::MOUSETEXT) == on + "\x53" + off);
    CHECK(convert(kBoxHorizontal + kRightArrow, TEXT_ENCODING::MOUSETEXT) == on + "\x53\x55" + off);
    CHECK(convert("a" + kBoxHorizontal + "b", TEXT_ENCODING::MOUSETEXT) == "a" + on + "\x53" + off + "b");
}

TEST_CASE("MouseText is closed before a line break")
{
    CHECK(convert(kBoxHorizontal + "\n", TEXT_ENCODING::MOUSETEXT, "\r") ==
          "\x0F\x1B\x53\x18\x0E\r");
}

TEST_CASE("a character is transliterated where the encoding lacks it and mapped where it has it")
{
    CHECK(convert(kEAcute, TEXT_ENCODING::ASCII) == "e");
    CHECK(convert(kEAcute, TEXT_ENCODING::ATASCII) == "e");
    CHECK(convert(kEAcute, TEXT_ENCODING::MSX) == "\x82");
    CHECK(convert("\xE2\x80\x94", TEXT_ENCODING::PETSCII) == "--"); // em dash
}

TEST_CASE("a character the encoding cannot spell becomes a question mark")
{
    CHECK(convert("~", TEXT_ENCODING::PETSCII) == "?");
    CHECK(convert("{}", TEXT_ENCODING::ATASCII) == "??");
}

TEST_CASE("a character with no ASCII spelling is dropped")
{
    CHECK(convert("a\xE2\x80\x8B" "b", TEXT_ENCODING::ASCII) == "ab"); // zero width space
}

TEST_CASE("every line break becomes the eol")
{
    const std::string eol = "\x9B";

    CHECK(convert("a\r\nb", TEXT_ENCODING::ATASCII, eol) == "a\x9B" "b");
    CHECK(convert("a\rb", TEXT_ENCODING::ATASCII, eol) == "a\x9B" "b");
    CHECK(convert("a\nb", TEXT_ENCODING::ATASCII, eol) == "a\x9B" "b");
    CHECK(convert("a" + kLineSeparator + "b", TEXT_ENCODING::ATASCII, eol) == "a\x9B" "b");
    CHECK(convert("a\n\nb", TEXT_ENCODING::ATASCII, eol) == "a\x9B\x9B" "b");
    CHECK(convert("a\r\n\r\nb", TEXT_ENCODING::ASCII, "\r") == "a\r\rb");
}

TEST_CASE("a tab becomes a space and other controls are dropped")
{
    CHECK(convert("a\tb", TEXT_ENCODING::ATASCII) == "a b");
    CHECK(convert("a\x01\x1Fz", TEXT_ENCODING::ASCII) == "az");
}

TEST_CASE("invalid and truncated UTF-8 is skipped")
{
    CHECK(convert("a\xFF" "b", TEXT_ENCODING::ASCII) == "ab");
    CHECK(convert("a\xE2\x94", TEXT_ENCODING::ATASCII) == "a");
    CHECK(convert("a\xC0\x80" "b", TEXT_ENCODING::ASCII) == "ab");
}

TEST_CASE("empty input gives empty output")
{
    CHECK(convert("", TEXT_ENCODING::MOUSETEXT).empty());
}

namespace {

std::string mixed(const std::string &text, TEXT_ENCODING encoding)
{
    return fn_mixed_to_native(text, encoding);
}

} // namespace

TEST_CASE("mixed text keeps ASCII, controls and line breaks as they are")
{
    const std::string text = "a\r\nb\tc\x01" "d\n";

    CHECK(mixed(text, TEXT_ENCODING::ATASCII) == text);
}

TEST_CASE("mixed text keeps native bytes and invalid UTF-8")
{
    CHECK(mixed("abc" + kBoxHorizontal + "\x9B", TEXT_ENCODING::ATASCII) == "abc\x12\x9B");
    CHECK(mixed("\x9B" "a\xFF" "b\xE2\x94", TEXT_ENCODING::ATASCII) == "\x9B" "a\xFF" "b\xE2\x94");
}

TEST_CASE("mixed text keeps ASCII case on CoCo but converts other characters")
{
    CHECK(mixed("Hello", TEXT_ENCODING::COCO) == "Hello");
    CHECK(mixed("a" + kLowerHalfBlock, TEXT_ENCODING::COCO) == "a\x83");
}

TEST_CASE("mixed text converts a character as fn_unicode_to_encoding does")
{
    CHECK(mixed(kEAcute, TEXT_ENCODING::CP437) == "\x82");
    CHECK(mixed(kEAcute, TEXT_ENCODING::ASCII) == "e");
    CHECK(mixed(kEAcute, TEXT_ENCODING::NATIVE) == "e");
    CHECK(mixed(kLineSeparator, TEXT_ENCODING::ASCII) == convert(kLineSeparator, TEXT_ENCODING::ASCII, ""));
}

TEST_CASE("mixed text closes a MouseText run before a raw byte")
{
    const std::string on = "\x0F\x1B";
    const std::string off = "\x18\x0E";

    CHECK(mixed(kBoxHorizontal + "\x9B", TEXT_ENCODING::MOUSETEXT) == on + "\x53" + off + "\x9B");
    CHECK(mixed(kBoxHorizontal + "\r", TEXT_ENCODING::MOUSETEXT) == on + "\x53" + off + "\r");
}

TEST_CASE("mixed text treats an encoded U+FFFD as a character")
{
    const std::string replacement = "\xEF\xBF\xBD";

    CHECK(mixed("a" + replacement + "b", TEXT_ENCODING::ASCII) == convert("a" + replacement + "b", TEXT_ENCODING::ASCII));
    CHECK(mixed(replacement, TEXT_ENCODING::ASCII) != replacement);
}
