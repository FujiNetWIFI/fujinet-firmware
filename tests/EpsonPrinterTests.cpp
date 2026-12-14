#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <cmath>
#include <cstdio>
#include <cstring>
#include <regex>
#include <string>

#include "atari_xmm801.h"
#include "epson_80.h"

// FileSystem links DirCache, which filters with this; these tests never list a directory.
bool util_wildcard_match(const char *, const char *) { return true; }

// Link-time stand-ins: only pdf_add_fonts() reads the font files, and no test closes a job.
long util_parseInt(FILE *file) { (void)file; return 0; }
long util_parseInt(FILE *file, char skipChar) { (void)file; (void)skipChar; return 0; }

namespace
{

template <class Emulator> class testPrinter : public Emulator
{
public:
    testPrinter()
    {
        this->_file = tmpfile();
        this->post_new_file();
    }

    // One WRITE: the buffer that a bus device passes to process().
    std::string print(const std::string &text)
    {
        REQUIRE(text.size() <= 255);
        memcpy(this->buffer, text.data(), text.size());
        this->process_buffer(text.size(), 0, 0);
        fflush(this->_file);
        long end = ftell(this->_file);
        std::string out(end, '\0');
        rewind(this->_file);
        REQUIRE(fread(out.data(), 1, end, this->_file) == static_cast<size_t>(end));
        return out;
    }
};

// The y position of the first TJ string that holds exactly this text, NAN if none does.
double line_y(const std::string &stream, const std::string &text)
{
    std::regex token(R"((-?[0-9.]+) (-?[0-9.]+) Td|\[\(([^)]*)\)\]TJ)");
    double ypos = 0;
    for (std::sregex_iterator tok(stream.begin(), stream.end(), token), end; tok != end; ++tok)
    {
        if ((*tok)[1].matched)
            ypos += std::stod((*tok)[2]);
        else if ((*tok)[3] == text)
            return ypos;
    }
    return NAN;
}

const std::string FULL(80, 'a');
constexpr double LINE_2 = 752; // 12 pt lines below y=776

} // namespace

TEST_CASE("a byte the Epson 80 does not print does not wrap a full line")
{
    for (std::string skipped : {"\x07", "\x1f", "\x1b" "E", "\x1b-K"})
    {
        CAPTURE(skipped);
        CHECK(line_y(testPrinter<epson80>().print(FULL + skipped + "\rB\r"), "B") == LINE_2);
    }
    for (std::string printed : {" B", "\x7f" "B"})
    {
        CAPTURE(printed);
        CHECK(line_y(testPrinter<epson80>().print(FULL + printed + "\r"), printed) == LINE_2);
    }
}

TEST_CASE("dot graphics after a full line start on the next line")
{
    for (char command : std::string("KLYZ"))
    {
        CAPTURE(command);
        std::string pdf =
            testPrinter<epson80>().print(FULL + "\x1b" + command + "\x01" + '\0' + "\xff\r");
        CHECK(pdf.find("Td", pdf.find(FULL)) < pdf.find("/F15"));
    }
}

TEST_CASE("an XMM801 international character still wraps a full line")
{
    std::string pdf = testPrinter<xmm801>().print("\x1b\x17" + FULL + "\x01\x9b");
    CHECK(line_y(pdf, "\xf9") == LINE_2);
}

// The kern TJ puts after "A" for a backspace, as a distance in points at 9 pt and 120 Tz.
template <class Emulator> double backspace_points()
{
    std::string pdf = testPrinter<Emulator>().print("A\x08_");
    std::smatch kern;
    REQUIRE(std::regex_search(pdf, kern, std::regex(R"(\(A\)(-?[0-9.]+)\(_)")));
    return std::stod(kern[1]) / 1000 * 9 * 1.2;
}

TEST_CASE("a backspace moves back one character width")
{
    CHECK(backspace_points<epson80>() == doctest::Approx(7.2).epsilon(0.001));
    CHECK(backspace_points<xmm801>() == doctest::Approx(7.2).epsilon(0.001));
}
