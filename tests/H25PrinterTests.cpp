#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <set>
#include <string>
#include <vector>

#include "heathkit_h25.h"

// FileSystem links DirCache, which filters with this; these tests never list a directory.
bool util_wildcard_match(const char *, const char *) { return true; }

// Link-time stand-ins: only pdf_add_fonts() reads the font files, and no test closes a job.
long util_parseInt(FILE *file) { (void)file; return 0; }
long util_parseInt(FILE *file, char skipChar) { (void)file; (void)skipChar; return 0; }

namespace
{

constexpr double LEFT = 60.3;
constexpr double CELL = 7.2;
constexpr double TOP = 792. + 12. * 5. / 18.; // line 1's baseline is one line below

double line_y(int line, double spacing = 12., double top = TOP)
{
    return top - spacing * line;
}

class testH25 : public heathkitH25
{
public:
    testH25() { new_document(); }

    // What closing a job and starting the next does, short of writing the fonts.
    void new_document()
    {
        if (_file != nullptr)
        {
            if (!TOPflag)
                pdf_end_page();
            fclose(_file);
        }
        _file = tmpfile();
        post_new_file();
    }

    // One WRITE: the buffer that a bus device passes to process().
    void write(const std::string &text)
    {
        for (size_t pos = 0; pos < text.size(); pos += 255)
        {
            std::string part = text.substr(pos, 255);
            memcpy(buffer, part.data(), part.size());
            process_buffer(part.size(), 0, 0);
        }
    }

    void write_in_chunks(const std::string &text, size_t len)
    {
        for (size_t pos = 0; pos < text.size(); pos += len)
            write(text.substr(pos, len));
    }

    std::string stream()
    {
        fflush(_file);
        long end = ftell(_file);
        std::string out(end, '\0');
        rewind(_file);
        REQUIRE(fread(out.data(), 1, end, _file) == static_cast<size_t>(end));
        fseek(_file, end, SEEK_SET);
        return out;
    }

    bool font_used(int number) const { return fontUsed[number - 1]; }
};

struct Glyph
{
    int page;
    int font;
    double xpos;
    double ypos;
    char code;
    double size;
    double scale;
};

struct Printout
{
    std::vector<double> heights; // MediaBox height of each page
    std::vector<Glyph> glyphs;

    std::vector<Glyph> font(int number) const
    {
        std::vector<Glyph> out;
        for (auto &glyph : glyphs)
            if (glyph.font == number)
                out.push_back(glyph);
        return out;
    }

    std::string text(int page = 0) const
    {
        std::string out;
        for (auto &glyph : glyphs)
            if (glyph.page == page && glyph.font == 1)
                out += glyph.code;
        return out;
    }

    const Glyph &first(char code) const
    {
        for (auto &glyph : glyphs)
            if (glyph.font == 1 && glyph.code == code)
                return glyph;
        FAIL("no glyph ", code);
        return glyphs.front();
    }
};

// Advance widths in 1/1000 em: the Epson text font and the pin font.
double advance(int font)
{
    return font == 15 ? 133. : 667.;
}

// Runs the text operators of every page's content stream.
Printout read(const std::string &pdf)
{
    Printout out;
    size_t pos = 0;
    while ((pos = pdf.find("/MediaBox [0 0 ", pos)) != std::string::npos)
    {
        double width = 0, height = 0;
        sscanf(pdf.c_str() + pos, "/MediaBox [0 0 %lf %lf]", &width, &height);
        out.heights.push_back(height);
        pos++;
    }

    int page = -1;
    size_t start = 0;
    while ((start = pdf.find("stream\n", start)) != std::string::npos)
    {
        if (start >= 3 && pdf.compare(start - 3, 3, "end") == 0)
        {
            start++;
            continue;
        }
        page++;
        start += 7;
        size_t stop = pdf.find("endstream", start);
        std::string body = pdf.substr(start, stop == std::string::npos ? std::string::npos
                                                                        : stop - start);

        int font = 0;
        double size = 0, scale = 100, rise = 0, lineX = 0, lineY = 0, textX = 0;
        std::vector<std::string> operands;
        size_t idx = 0;
        auto glyph_width = [&](int fnt) { return advance(fnt) / 1000. * size * scale / 100.; };
        while (idx < body.size())
        {
            char chr = body[idx];
            if (isspace(static_cast<unsigned char>(chr)))
            {
                idx++;
                continue;
            }
            if (chr == '[')
            {
                // a TJ array: strings and kerns
                idx++;
                while (idx < body.size() && body[idx] != ']')
                {
                    if (body[idx] == '(')
                    {
                        // the open page's last line has no closing ")]TJ" yet
                        idx++;
                        while (idx < body.size() && body[idx] != ')')
                        {
                            if (body[idx] == '\\')
                                idx++;
                            out.glyphs.push_back(
                                {page, font, textX, lineY + rise, body[idx], size, scale});
                            textX += glyph_width(font);
                            idx++;
                        }
                        idx++;
                    }
                    else if (isspace(static_cast<unsigned char>(body[idx])))
                        idx++;
                    else
                    {
                        size_t used = 0;
                        double kern = std::stod(body.substr(idx), &used);
                        textX -= kern / 1000. * size * scale / 100.;
                        idx += used;
                    }
                }
                idx++;
                continue;
            }
            size_t end = idx;
            while (end < body.size() && !isspace(static_cast<unsigned char>(body[end])) &&
                   body[end] != '[')
                end++;
            std::string word = body.substr(idx, end - idx);
            idx = end;
            if (word == "BT")
                lineX = lineY = textX = 0;
            else if (word == "Tf")
            {
                font = std::stoi(operands[0].substr(2));
                size = std::stod(operands[1]);
            }
            else if (word == "Tz")
                scale = std::stod(operands[0]);
            else if (word == "Ts")
                rise = std::stod(operands[0]);
            else if (word == "Td")
            {
                lineX += std::stod(operands[0]);
                lineY += std::stod(operands[1]);
                textX = lineX;
            }
            else if (word != "TJ" && word != "ET")
            {
                operands.push_back(word);
                continue;
            }
            operands.clear();
        }
    }
    return out;
}

Printout print(const std::string &text)
{
    testH25 printer;
    printer.write(text);
    return read(printer.stream());
}

bool close_to(double left, double right, double tolerance = .01)
{
    return std::fabs(left - right) <= tolerance;
}

// Pin glyph '1'..'9': the center of its dot above the baseline, in 1/1000 em.
double pin_center(char pin)
{
    return pin == '9' ? -200. : (pin - '2') * 100.;
}

} // namespace

TEST_CASE("the default form is 14 7/8 by 11 in with text at 10 cpi in the Epson font")
{
    auto out = print("A");
    REQUIRE(out.heights.size() == 1);
    CHECK(out.heights[0] == 792);
    REQUIRE(out.glyphs.size() == 1);
    CHECK(out.glyphs[0].font == 1);
    CHECK(close_to(out.glyphs[0].xpos, LEFT));
    CHECK(close_to(out.glyphs[0].ypos, line_y(1)));
    CHECK(close_to(out.glyphs[0].scale, CELL / 6.003 * 100.));
}

TEST_CASE("each pitch fits its number of columns in the 13.2 in line")
{
    struct pitchCase
    {
        const char *command;
        int columns;
        double cpi;
    };
    for (auto pitch : {pitchCase{"", 132, 10.}, pitchCase{"\x1b[w", 132, 10.},
                       pitchCase{"\x1b[0w", 132, 10.}, pitchCase{"\x1b[1w", 132, 10.},
                       pitchCase{"\x1b[2w", 158, 12.}, pitchCase{"\x1b[3w", 174, 13.2},
                       pitchCase{"\x1b[4w", 217, 16.5}})
    {
        CAPTURE(pitch.command);
        auto out = print(std::string(pitch.command) + std::string(pitch.columns + 1, 'X'));
        REQUIRE(out.glyphs.size() == static_cast<size_t>(pitch.columns) + 1);
        const Glyph &last = out.glyphs[pitch.columns - 1];
        const Glyph &wrapped = out.glyphs[pitch.columns];
        CHECK(close_to(out.glyphs[1].xpos - out.glyphs[0].xpos, 72. / pitch.cpi, .002));
        CHECK(close_to(last.xpos, LEFT + (pitch.columns - 1) * 72. / pitch.cpi, .1));
        CHECK(close_to(last.ypos, line_y(1)));
        CHECK(close_to(wrapped.xpos, LEFT));
        CHECK(close_to(wrapped.ypos, line_y(2)));
    }
}

TEST_CASE("a right margin wraps the line there")
{
    auto out = print("\x1b[;80s" + std::string(81, 'X'));
    REQUIRE(out.glyphs.size() == 81);
    CHECK(close_to(out.glyphs[79].ypos, line_y(1)));
    CHECK(close_to(out.glyphs[80].xpos, LEFT));
    CHECK(close_to(out.glyphs[80].ypos, line_y(2)));
}

TEST_CASE("discard mode drops what is past the margin until the line ends")
{
    auto out = print("\x1b[?7h" + std::string(140, 'X') + "\rB\x1b[?7l" +
                     std::string(140, 'Y'));
    CHECK(out.text() == std::string(132, 'X') + "B" + std::string(140, 'Y'));
    CHECK(close_to(out.first('B').ypos, line_y(2)));
    CHECK(close_to(out.first('B').xpos, LEFT));
    CHECK(close_to(out.glyphs.back().ypos, line_y(3)));
}

TEST_CASE("a form holds 66 lines at 6 lpi, 88 at 8 lpi, and the skip fold shortens it")
{
    std::string lines;
    for (int line = 0; line < 90; line++)
        lines += "L\r";

    auto six = print(lines);
    CHECK(six.text(0).size() == 66);
    CHECK(close_to(six.font(1)[65].ypos, line_y(66)));
    CHECK(close_to(six.font(1)[66].ypos, line_y(1)));
    CHECK(six.font(1)[66].page == 1);

    auto eight = print("\x1b[2x" + lines);
    CHECK(eight.text(0).size() == 88);

    auto skip = print("\x1b[1z" + lines);
    CHECK(skip.text(0).size() == 64);
}

TEST_CASE("form length takes effect at the next form")
{
    auto out = print("A\r\x1b[1yB\x0c" "C");
    REQUIRE(out.heights.size() == 2);
    CHECK(out.heights[0] == 792);
    CHECK(out.heights[1] == 1008);
    CHECK(out.first('C').page == 1);
    CHECK(close_to(out.first('C').ypos, line_y(1, 12., 1008. + 12. * 5. / 18.)));

    std::string lines;
    for (int line = 0; line < 13; line++)
        lines += "L\r";
    auto shortest = print("\x1b[15yA\x0c" + lines);
    REQUIRE(shortest.heights.size() == 3);
    CHECK(shortest.heights[1] == 144);
    CHECK(shortest.text(1).size() == 12);
}

TEST_CASE("form feed starts the next form at line 1")
{
    auto out = print("A\rB\x14" "C\x0c" "D");
    CHECK(out.first('D').page == 1);
    CHECK(close_to(out.first('D').ypos, line_y(1)));
    CHECK(close_to(out.first('D').xpos, LEFT));
}

TEST_CASE("a form feed at the top of an empty form makes no blank page")
{
    auto out = print("\x0c\x0c" "A");
    CHECK(out.heights.size() == 1);
    CHECK(out.first('A').page == 0);

    std::string full;
    for (int line = 0; line < 66; line++)
        full += "L\r";
    auto after = print(full + "\x0cX");
    CHECK(after.heights.size() == 2);
    CHECK(after.first('X').page == 1);
    CHECK(close_to(after.first('X').ypos, line_y(1)));
}

TEST_CASE("reverse line feed moves up a line and stops at line 1")
{
    auto out = print("A\rB\x14" "C\rD");
    CHECK(close_to(out.first('C').ypos, line_y(1)));
    CHECK(close_to(out.first('C').xpos, LEFT + CELL));
    CHECK(close_to(out.first('D').ypos, line_y(2)));

    auto esc = print("A\rB\x1bM" "C");
    CHECK(close_to(esc.first('C').ypos, line_y(1)));

    auto top = print("A\x14" "B");
    CHECK(close_to(top.first('B').ypos, line_y(1)));
}

TEST_CASE("SI sends the head home on the same line")
{
    auto out = print("ABC\x0fX");
    CHECK(close_to(out.first('X').xpos, LEFT));
    CHECK(close_to(out.first('X').ypos, line_y(1)));
}

TEST_CASE("horizontal tabs")
{
    SUBCASE("every eighth column by default")
    {
        auto out = print("A\tB\tC");
        CHECK(close_to(out.first('B').xpos, LEFT + 8 * CELL));
        CHECK(close_to(out.first('C').xpos, LEFT + 16 * CELL));
    }
    SUBCASE("cleared, a tab does nothing")
    {
        auto out = print("\x1b[2gA\tB");
        CHECK(close_to(out.first('B').xpos, LEFT + CELL));
        auto esc = print("\x1b" "2A\tB");
        CHECK(close_to(esc.first('B').xpos, LEFT + CELL));
    }
    SUBCASE("ESC H sets one at the active column")
    {
        auto out = print("\x1b[2gAAAA\x1bH\r\tB");
        CHECK(close_to(out.first('B').xpos, LEFT + 4 * CELL));
    }
    SUBCASE("ESC [ 0 g clears the one at the active column")
    {
        auto out = print("AAAAAAAA\x1b[0g\r\tB");
        CHECK(close_to(out.first('B').xpos, LEFT + 16 * CELL));
    }
    SUBCASE("ESC [ t restores every eighth column")
    {
        auto out = print("\x1b[2g\x1b[t\tB");
        CHECK(close_to(out.first('B').xpos, LEFT + 8 * CELL));
    }
    SUBCASE("a list sets and clears stops")
    {
        auto out = print("\x1b[2g\x1b[5;20;30u\x1b[30v\tA\tB\tC");
        CHECK(close_to(out.first('A').xpos, LEFT + 4 * CELL));
        CHECK(close_to(out.first('B').xpos, LEFT + 19 * CELL));
        CHECK(close_to(out.first('C').xpos, LEFT + 20 * CELL));
    }
    SUBCASE("more than 20 values are ignored")
    {
        std::string list;
        for (int column = 2; column <= 22; column++)
            list += std::to_string(column) + (column < 22 ? ";" : "");
        auto out = print("\x1b[2g\x1b[" + list + "u\tB");
        CHECK(close_to(out.first('B').xpos, LEFT));
    }
    SUBCASE("a stop past the right margin is not taken")
    {
        auto out = print("\x1b[;8s\tB");
        CHECK(close_to(out.first('B').xpos, LEFT));
    }
}

TEST_CASE("vertical tabs")
{
    auto every = print("A\x0b" "B");
    CHECK(close_to(every.first('B').ypos, line_y(2)));
    CHECK(close_to(every.first('B').xpos, LEFT + CELL));

    auto list = print("\x1b[2r\x1b[10;20pA\x0b" "B\x0b" "C\x0b" "D");
    CHECK(close_to(list.first('B').ypos, line_y(10)));
    CHECK(close_to(list.first('C').ypos, line_y(20)));
    CHECK(list.first('D').page == 1);
    CHECK(close_to(list.first('D').ypos, line_y(1)));

    auto set_here = print("\x1b[2r\r\r\r\x1bJ\x0c" "A\x0b" "B");
    CHECK(set_here.first('B').page == 1);
    CHECK(close_to(set_here.first('B').ypos, line_y(4)));
}

TEST_CASE("SO prints double width until the line ends")
{
    auto out = print("\x0e" + std::string(67, 'W'));
    REQUIRE(out.glyphs.size() == 67);
    CHECK(close_to(out.glyphs[65].ypos, line_y(1)));
    CHECK(close_to(out.glyphs[1].xpos - out.glyphs[0].xpos, 2 * CELL));
    CHECK(close_to(out.glyphs[66].ypos, line_y(2)));
    CHECK(close_to(out.glyphs[66].scale, CELL / 6.003 * 100.));

    auto after_cr = print("\x0e" "A\rBC");
    CHECK(close_to(after_cr.first('C').xpos - after_cr.first('B').xpos, CELL));
}

TEST_CASE("graphics mode draws 0x5E-0x7E with the pin font")
{
    testH25 printer;
    printer.write("\x1b[10m`A\x1b[11m`");
    auto out = read(printer.stream());
    CHECK(printer.font_used(15));

    auto pins = out.font(15);
    // 0x60 is a vertical bar 2 dots wide and 9 rows tall
    REQUIRE(pins.size() == 18);
    std::set<double> columns;
    for (auto &pin : pins)
    {
        CHECK(close_to(pin.size, 12. * 10. / 9., .001));
        double center = pin.xpos + 47.5 / 1000. * pin.size * pin.scale / 100.;
        columns.insert(std::round(center * 100.) / 100.);
    }
    CHECK(columns == std::set<double>{std::round((LEFT + 5 * .6) * 100.) / 100.,
                                      std::round((LEFT + 7 * .6) * 100.) / 100.});

    // letters stay text, and the glyph advanced one cell
    CHECK(close_to(out.first('A').xpos, LEFT + CELL));
    CHECK(out.text() == "A`");
}

TEST_CASE("every graphic glyph advances exactly one cell")
{
    std::string all;
    for (int code = 0x5E; code <= 0x7E; code++)
        all += static_cast<char>(code);
    for (const char *setup : {"", "\x1b[2x", "\x1b[4w", "\x0e"})
    {
        CAPTURE(setup);
        auto out = print(std::string(setup) + "\x1b[10m" + all + "\x1b[11mZ");
        double cell = std::string(setup) == "\x1b[4w" ? 72. / 16.5
                      : std::string(setup) == "\x0e" ? 2 * CELL
                                                      : CELL;
        CHECK(close_to(out.first('Z').xpos, LEFT + 33 * cell));
    }
}

TEST_CASE("a vertical bar on two lines joins at an even dot pitch")
{
    auto out = print("\x1b[10m`\r`");
    std::set<long> rows;
    for (auto &pin : out.font(15))
        rows.insert(std::lround((pin.ypos + pin_center(pin.code) / 1000. * pin.size) * 1000.));
    REQUIRE(rows.size() == 18);
    std::vector<long> sorted(rows.begin(), rows.end());
    for (size_t idx = 1; idx < sorted.size(); idx++)
        CHECK(std::abs(sorted[idx] - sorted[idx - 1] - 1333) <= 2);
}

TEST_CASE("the font is selected again after an automatic page break")
{
    std::string lines;
    for (int line = 0; line < 66; line++)
        lines += "\x60\r";
    auto graphic = print("\x1b[10m" + lines + "\x60");
    REQUIRE(!graphic.glyphs.empty());
    CHECK(graphic.glyphs.back().page == 1);
    CHECK(graphic.glyphs.back().font == 15);

    std::string text;
    for (int line = 0; line < 66; line++)
        text += "A\r";
    auto narrow = print("\x1b[3w" + text + "A");
    CHECK(narrow.glyphs.back().page == 1);
    CHECK(close_to(narrow.glyphs.back().scale, 72. / 13.2 / 6.003 * 100., .001));
}

TEST_CASE("the output does not depend on how the bytes are split into writes")
{
    std::string text = "Head\x1b[2w line\r\x1b[10mabc`\x1b[11m\tT\x0e" "D\r\x14" "U\x1b[;40s" +
                       std::string(50, 'w') + "\r\x1b[2x\x0b" "V\x0c" "E\x0f" "F";
    testH25 whole;
    whole.write(text);
    std::string expected = whole.stream();

    for (size_t len : {1, 2, 3, 7, 80})
    {
        CAPTURE(len);
        testH25 printer;
        printer.write_in_chunks(text, len);
        CHECK(printer.stream() == expected);
    }
}

TEST_CASE("bytes the H-25 does not print are ignored")
{
    testH25 printer;
    printer.write("\x07\x03\x06\x11\x13\x7f\x80\xff" "A");
    printer.write("\x9b");
    printer.write("\x1bxB\x1b[5jC");
    auto out = read(printer.stream());
    CHECK(out.text() == "ABC");

    auto aborted = print("A\x1b[5\rB");
    CHECK(close_to(aborted.first('B').ypos, line_y(2)));
}

TEST_CASE("a byte the H-25 does not print does not wrap a full line")
{
    std::string full(132, 'X');
    for (std::string skipped : {"\x1b[0w", "\x07", "\x7f"})
    {
        CAPTURE(skipped);
        CHECK(close_to(print(full + skipped + "\rB").first('B').ypos, line_y(2)));
    }
    CHECK(close_to(print(full + "\x1b[0w~").first('~').ypos, line_y(2)));
    CHECK(close_to(print(full + " ~").first('~').xpos, LEFT + CELL));
}

TEST_CASE("PDF string delimiters are escaped")
{
    testH25 printer;
    printer.write("(\\)");
    std::string pdf = printer.stream();
    CHECK(pdf.find("[(\\(\\\\\\)") != std::string::npos);
    CHECK(read(pdf).text() == "(\\)");
}

TEST_CASE("ESC c restores the defaults")
{
    auto out = print("\x1b[4w\x1b[2x\x1b[10m\x1b[?7h\x1b[2g\x0e" "\x1b" "cA`\tB\rC");
    CHECK(close_to(out.first('A').scale, CELL / 6.003 * 100.));
    CHECK(out.font(15).empty());
    CHECK(close_to(out.first('B').xpos, LEFT + 8 * CELL));
    CHECK(close_to(out.first('C').ypos - out.first('A').ypos, -12.));
}

TEST_CASE("a new document keeps the settings but not a half-received sequence")
{
    testH25 printer;
    printer.write("\x1b[2w\x1b[");
    printer.new_document();
    printer.write("A");
    auto out = read(printer.stream());
    CHECK(out.text() == "A");
    CHECK(close_to(out.first('A').scale, 6. / 6.003 * 100.));
}
