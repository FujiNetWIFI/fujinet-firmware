#include "heathkit_h25.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iterator>
#include <limits>

#include "../../include/debug.h"

namespace
{

constexpr double PAGE_WIDTH = 1071.0; // 14 7/8 in
constexpr double LINE_WIDTH = 950.4;  // 13.2 in
constexpr double LEFT_MARGIN = (PAGE_WIDTH - LINE_WIDTH) / 2.0;
constexpr double MARGIN_SLACK = .072; // the base printer's wrap tolerance

constexpr uint8_t TEXT_FONT = 1;      // FXMatrix105MonoPicaRegular
constexpr double TEXT_SIZE = 9.0;
constexpr double TEXT_ADVANCE = 6.003; // 667 units at 9 pt
constexpr uint8_t BASE_SCALE = 120;

constexpr uint8_t PIN_FONT = 15;         // FX9pins
constexpr double PIN_ADVANCE = .133;     // em
constexpr double PIN_DOT_WIDTH = .105;   // em
constexpr double PIN_DOT_CENTER = .0475; // em, right of the glyph origin
constexpr double PIN_ROW_PITCH = .1;     // em; 9 rows fill 0.9 em
constexpr char PIN_FOR_ROW[] = "876543219";

constexpr uint8_t FIRST_GRAPHIC = 0x5E;
constexpr uint8_t LAST_GRAPHIC = 0x7E;
constexpr unsigned GLYPH_ROWS = 9;
constexpr unsigned GLYPH_COLUMNS = 12; // half-dot steps; full dots fall on odd columns

constexpr double PITCH_WIDTHS[] = {72. / 10., 72. / 10., 72. / 12., 72. / 13.2, 72. / 16.5};
constexpr double LINE_SPACINGS[] = {72. / 6., 72. / 6., 72. / 8.};
constexpr unsigned SKIP_LINES[] = {0, 2, 4, 6};
constexpr double FORM_HEIGHTS[] = {11. * 72., 14. * 72., 10. * 72., 8.5 * 72.,
                                   8. * 72.,  7. * 72.,  6. * 72.,  5.5 * 72.,
                                   5. * 72.,  4.25 * 72., 4. * 72., 11. / 3. * 72.,
                                   3.5 * 72., 10. / 3. * 72., 3. * 72., 2. * 72.};

// The graphics character set from page 26 of the manual, top row first. Two rows of that
// table are drawn one dot row short; their bars and blocks are carried to the bottom row.
constexpr uint16_t GRAPHIC_GLYPHS[LAST_GRAPHIC - FIRST_GRAPHIC + 1][GLYPH_ROWS] = {
    { // 5E
        0b000000000000,
        0b000010101000,
        0b001010101010,
        0b001010101010,
        0b001010101010,
        0b000010101000,
        0b000000000000,
        0b000000000000,
        0b000000000000,
    },
    { // 5F
        0b010101010101,
        0b000101010101,
        0b000101010101,
        0b000001010101,
        0b000000010101,
        0b000000010101,
        0b000000000101,
        0b000000000101,
        0b000000000001,
    },
    { // 60
        0b000001010000,
        0b000001010000,
        0b000001010000,
        0b000001010000,
        0b000001010000,
        0b000001010000,
        0b000001010000,
        0b000001010000,
        0b000001010000,
    },
    { // 61
        0b000000000000,
        0b000000000000,
        0b000000000000,
        0b010101010101,
        0b010101010101,
        0b000000000000,
        0b000000000000,
        0b000000000000,
        0b000000000000,
    },
    { // 62
        0b000001010000,
        0b000001010000,
        0b000001010000,
        0b010101010101,
        0b010101010101,
        0b000001010000,
        0b000001010000,
        0b000001010000,
        0b000001010000,
    },
    { // 63
        0b000000000000,
        0b000000000000,
        0b000000000000,
        0b010101010000,
        0b010101010000,
        0b000001010000,
        0b000001010000,
        0b000001010000,
        0b000001010000,
    },
    { // 64
        0b000001010000,
        0b000001010000,
        0b000001010000,
        0b010101010000,
        0b010101010000,
        0b000000000000,
        0b000000000000,
        0b000000000000,
        0b000000000000,
    },
    { // 65
        0b000001010000,
        0b000001010000,
        0b000001010000,
        0b000001010101,
        0b000001010101,
        0b000000000000,
        0b000000000000,
        0b000000000000,
        0b000000000000,
    },
    { // 66
        0b000000000000,
        0b000000000000,
        0b000000000000,
        0b000001010101,
        0b000001010101,
        0b000001010000,
        0b000001010000,
        0b000001010000,
        0b000001010000,
    },
    { // 67
        0b000000100000,
        0b000000100000,
        0b001010101010,
        0b000000100000,
        0b000000100000,
        0b000000000000,
        0b001010101010,
        0b000000000000,
        0b000000000000,
    },
    { // 68
        0b000000000000,
        0b000000000000,
        0b000000100000,
        0b000000001000,
        0b001010101010,
        0b000000001000,
        0b000000100000,
        0b000000000000,
        0b000000000000,
    },
    { // 69
        0b010001000100,
        0b000100010001,
        0b010001000100,
        0b000100010001,
        0b010001000100,
        0b000100010001,
        0b010001000100,
        0b000100010001,
        0b010001000100,
    },
    { // 6A
        0b010101000000,
        0b010101000000,
        0b010101000000,
        0b010101000000,
        0b000000010101,
        0b000000010101,
        0b000000010101,
        0b000000010101,
        0b000000010101,
    },
    { // 6B
        0b000000000000,
        0b000000100000,
        0b000000100000,
        0b001000100010,
        0b000010101000,
        0b000000100000,
        0b000000000000,
        0b000000000000,
        0b000000000000,
    },
    { // 6C
        0b000000000000,
        0b000000000000,
        0b000000000000,
        0b000000010101,
        0b000000010101,
        0b000000010101,
        0b000000010101,
        0b000000010101,
        0b000000010101,
    },
    { // 6D
        0b000000000000,
        0b000000000000,
        0b000000000000,
        0b010101000000,
        0b010101000000,
        0b010101000000,
        0b010101000000,
        0b010101000000,
        0b010101000000,
    },
    { // 6E
        0b010101000000,
        0b010101000000,
        0b010101000000,
        0b010101000000,
        0b010101000000,
        0b010101000000,
        0b000000000000,
        0b000000000000,
        0b000000000000,
    },
    { // 6F
        0b000000010101,
        0b000000010101,
        0b000000010101,
        0b000000010101,
        0b000000010101,
        0b000000010101,
        0b000000000000,
        0b000000000000,
        0b000000000000,
    },
    { // 70
        0b010101010101,
        0b010101010101,
        0b010101010101,
        0b010101010101,
        0b010101010101,
        0b000000000000,
        0b000000000000,
        0b000000000000,
        0b000000000000,
    },
    { // 71
        0b000000010101,
        0b000000010101,
        0b000000010101,
        0b000000010101,
        0b000000010101,
        0b000000010101,
        0b000000010101,
        0b000000010101,
        0b000000010101,
    },
    { // 72
        0b010101010101,
        0b010101010100,
        0b010101010100,
        0b010101010000,
        0b010101000000,
        0b010101000000,
        0b010100000000,
        0b010100000000,
        0b010000000000,
    },
    { // 73
        0b000000000000,
        0b000000000000,
        0b000000000000,
        0b010101010101,
        0b010101010101,
        0b000001010000,
        0b000001010000,
        0b000001010000,
        0b000001010000,
    },
    { // 74
        0b000001010000,
        0b000001010000,
        0b000001010000,
        0b010101010000,
        0b010101010000,
        0b000001010000,
        0b000001010000,
        0b000001010000,
        0b000001010000,
    },
    { // 75
        0b000001010000,
        0b000001010000,
        0b000001010000,
        0b010101010101,
        0b010101010101,
        0b000000000000,
        0b000000000000,
        0b000000000000,
        0b000000000000,
    },
    { // 76
        0b000001010000,
        0b000001010000,
        0b000001010000,
        0b000001010101,
        0b000001010101,
        0b000001010000,
        0b000001010000,
        0b000001010000,
        0b000001010000,
    },
    { // 77
        0b010000000001,
        0b010100000101,
        0b000101010100,
        0b000001010000,
        0b000000100000,
        0b000001010000,
        0b000101010100,
        0b010100000101,
        0b010000000001,
    },
    { // 78
        0b000000000001,
        0b000000000101,
        0b000000010100,
        0b000001010000,
        0b000000100000,
        0b000001010000,
        0b000101000000,
        0b010100000000,
        0b010000000000,
    },
    { // 79
        0b010000000000,
        0b010100000000,
        0b000101000000,
        0b000001010000,
        0b000000100000,
        0b000001010000,
        0b000000010100,
        0b000000000101,
        0b000000000001,
    },
    { // 7A
        0b010101010101,
        0b010101010101,
        0b000000000000,
        0b000000000000,
        0b000000000000,
        0b000000000000,
        0b000000000000,
        0b000000000000,
        0b000000000000,
    },
    { // 7B
        0b000000000000,
        0b000000000000,
        0b000000000000,
        0b000000000000,
        0b000000000000,
        0b000000000000,
        0b000000000000,
        0b010101010101,
        0b010101010101,
    },
    { // 7C
        0b010100000000,
        0b010100000000,
        0b010100000000,
        0b010100000000,
        0b010100000000,
        0b010100000000,
        0b010100000000,
        0b010100000000,
        0b010100000000,
    },
    { // 7D
        0b000000000101,
        0b000000000101,
        0b000000000101,
        0b000000000101,
        0b000000000101,
        0b000000000101,
        0b000000000101,
        0b000000000101,
        0b000000000101,
    },
    { // 7E
        0b000001010101,
        0b000101010100,
        0b000101010100,
        0b000001010100,
        0b000000010100,
        0b000000010100,
        0b000000010100,
        0b000000000000,
        0b000000000000,
    },
};

template <typename TABLE, typename KEY>
auto find_entry(const TABLE &table, KEY key)
{
    return std::find_if(std::begin(table), std::end(table),
                        [key](const auto &entry) { return entry.code == key; });
}

} // namespace

const heathkitH25::controlCommand heathkitH25::CONTROL_COMMANDS[] = {
    {controlCode::horizontalTab, &heathkitH25::horizontal_tab},
    {controlCode::verticalTab, &heathkitH25::vertical_tab},
    {controlCode::formFeed, &heathkitH25::form_feed},
    {controlCode::shiftOut, &heathkitH25::shift_out},
    {controlCode::shiftIn, &heathkitH25::head_home},
    {controlCode::deviceControl4, &heathkitH25::reverse_line_feed},
    {controlCode::escape, &heathkitH25::start_escape},
};

const heathkitH25::escCommand heathkitH25::ESC_COMMANDS[] = {
    {'c', &heathkitH25::reset_to_defaults},
    {'H', &heathkitH25::set_tab_here},
    {'1', &heathkitH25::set_tab_here},
    {'2', &heathkitH25::clear_all_tabs},
    {'J', &heathkitH25::set_vertical_tab_here},
    {'3', &heathkitH25::set_vertical_tab_here},
    {'M', &heathkitH25::reverse_line_feed},
    {'[', &heathkitH25::start_csi},
};

const heathkitH25::csiCommand heathkitH25::CSI_COMMANDS[] = {
    {'m', false, &heathkitH25::csi_graphics},
    {'h', true, &heathkitH25::csi_discard},
    {'l', true, &heathkitH25::csi_wrap},
    {'w', false, &heathkitH25::csi_pitch},
    {'x', false, &heathkitH25::csi_line_spacing},
    {'g', false, &heathkitH25::csi_clear_tab},
    {'t', false, &heathkitH25::csi_tab_every_eighth},
    {'u', false, &heathkitH25::csi_set_tabs},
    {'v', false, &heathkitH25::csi_clear_tabs},
    {'r', false, &heathkitH25::csi_clear_vertical_tab},
    {'p', false, &heathkitH25::csi_set_vertical_tabs},
    {'q', false, &heathkitH25::csi_clear_vertical_tabs},
    {'z', false, &heathkitH25::csi_skip_fold},
    {'s', false, &heathkitH25::csi_right_margin},
    {'K', false, &heathkitH25::csi_clear_buffer},
    {'y', false, &heathkitH25::csi_form_length},
};

heathkitH25::heathkitH25()
{
    reset_settings();
    apply_geometry();
}

void heathkitH25::post_new_file()
{
    translate850 = false;
    _eol = ASCII_CR;
    shortname = "epson";

    pageWidth = PAGE_WIDTH;
    leftMargin = LEFT_MARGIN;
    // pdf_begin_text() selects this font on every page
    fontNumber = TEXT_FONT;
    fontSize = TEXT_SIZE;
    fontHorizScale = BASE_SCALE;
    textMode = true;

    pdf_dY = 0.;
    _state = parseState::text;
    _double_width = false;
    _page_seen = -1;
    apply_geometry();

    pdf_header();
}

void heathkitH25::pdf_clear_modes()
{
    _double_width = false;
    apply_geometry();
}

bool heathkitH25::pdf_will_print(uint16_t character) const
{
    uint8_t code = static_cast<uint8_t>(character);
    return _state == parseState::text && code >= ' ' && code <= LAST_GRAPHIC;
}

void heathkitH25::pdf_handle_char(uint16_t character, uint8_t aux1, uint8_t aux2)
{
    (void)aux1;
    (void)aux2;
    track_page();

    uint8_t code = static_cast<uint8_t>(character);
    if (code < ' ')
    {
        // a control code ends any sequence in progress; the base has already acted on CR
        _state = parseState::text;
        run_control(code);
        return;
    }

    if (_state == parseState::escape)
        handle_escape(code);
    else if (_state == parseState::csi)
        handle_csi(code);
    else
        handle_text(code);
}

void heathkitH25::reset_settings()
{
    _settings.pitchWidth = PITCH_WIDTHS[0];
    _settings.lineSpacing = LINE_SPACINGS[0];
    _settings.formHeight = FORM_HEIGHTS[0];
    _settings.skipLines = 0;
    _settings.rightMarginX = LINE_WIDTH;
    _settings.endMode = lineEnd::wrap;
    _settings.graphics = false;
    set_every_eighth_column();
    _settings.tabLines.set();
    _settings.tabLines.reset(0);
}

// The only place that turns the settings into the base printer's geometry.
void heathkitH25::apply_geometry()
{
    charWidth = _settings.pitchWidth * (_double_width ? 2. : 1.);
    lineHeight = _settings.lineSpacing;
    pageHeight = _settings.formHeight;
    // puts the top of line 1's pin rows at the top of the form
    topMargin = -lineHeight * 5. / 18.;
    bottomMargin = _settings.skipLines * lineHeight;
    printWidth = _settings.endMode == lineEnd::wrap ? _settings.rightMarginX
                                                    : std::numeric_limits<double>::max();
}

void heathkitH25::track_page()
{
    if (pdf_pageCounter != _page_seen)
        start_page();
}

// pdf_new_page() has just selected the base font at the top of a form.
void heathkitH25::start_page()
{
    _page_seen = pdf_pageCounter;
    _emitted = {TEXT_FONT, TEXT_SIZE, static_cast<double>(BASE_SCALE)};
    _page_top_y = pageHeight - topMargin;
    _page_has_ink = false;
}

void heathkitH25::ensure_font(uint8_t number, double size, double scale)
{
    // keep what the stream says, so kerns are computed from the same numbers
    size = std::round(size * 1000.) / 1000.;
    scale = std::round(scale * 1000.) / 1000.;
    if (_emitted.number == number && _emitted.size == size && _emitted.scale == scale)
        return;

    fprintf(_file, ")]TJ /F%u %.3f Tf %.3f Tz [(", number, size, scale);
    fontUsed[number - 1] = true;
    _emitted = {number, size, scale};
}

void heathkitH25::move_right(double points)
{
    double units = -points * 100000. / (_emitted.size * _emitted.scale);
    if (std::fabs(units) >= .0005)
        fprintf(_file, ")%.3f(", units);
}

bool heathkitH25::fits(double width) const
{
    return pdf_X + width <= _settings.rightMarginX + MARGIN_SLACK;
}

void heathkitH25::print_text(uint8_t code)
{
    if (!fits(charWidth))
        return;

    ensure_font(TEXT_FONT, TEXT_SIZE, charWidth / TEXT_ADVANCE * 100.);
    if (code == '\\' || code == '(' || code == ')')
        fputc('\\', _file);
    fputc(code, _file);
    pdf_X += charWidth;
    _page_has_ink = true;
}

// Each set dot is one pin glyph, overprinted at its half-dot column.
void heathkitH25::print_graphic(uint8_t code)
{
    if (!fits(charWidth))
        return;

    // 9 rows fill the line, so box drawing joins from line to line
    double size = lineHeight / (GLYPH_ROWS * PIN_ROW_PITCH);
    double step = charWidth / GLYPH_COLUMNS;
    // widen the dots so neighbors 2 steps apart still touch
    double scale = std::max(100., 100. * 2. * step / (PIN_DOT_WIDTH * size));
    ensure_font(PIN_FONT, size, scale);

    double emWidth = _emitted.size * _emitted.scale / 100.;
    double pen = 0.;
    const uint16_t *rows = GRAPHIC_GLYPHS[code - FIRST_GRAPHIC];
    for (unsigned column = 0; column < GLYPH_COLUMNS; column++)
    {
        uint16_t bit = 1 << (GLYPH_COLUMNS - 1 - column);
        double target = column * step - PIN_DOT_CENTER * emWidth;
        for (unsigned row = 0; row < GLYPH_ROWS; row++)
        {
            if ((rows[row] & bit) == 0)
                continue;
            move_right(target - pen);
            fputc(PIN_FOR_ROW[row], _file);
            pen = target + PIN_ADVANCE * emWidth;
        }
    }
    move_right(charWidth - pen);

    pdf_X += charWidth;
    _page_has_ink = true;
}

unsigned heathkitH25::current_column() const
{
    return 1 + static_cast<unsigned>(pdf_X / _settings.pitchWidth + .5);
}

unsigned heathkitH25::current_line() const
{
    double lines = (_page_top_y - (pdf_Y + pdf_dY)) / lineHeight;
    return lines < 1. ? 1 : static_cast<unsigned>(lines + .5);
}

unsigned heathkitH25::last_line() const
{
    double lines = (_page_top_y - bottomMargin) / lineHeight;
    return std::min<unsigned>(MAX_LINES, lines < 1. ? 1 : static_cast<unsigned>(lines));
}

// Positive is down the page. Held as a rise until the next line starts.
void heathkitH25::move_lines(int lines)
{
    pdf_dY -= lines * lineHeight;
    pdf_set_rise();
}

void heathkitH25::handle_text(uint8_t code)
{
    if (code > LAST_GRAPHIC)
        return;

    if (_settings.graphics && code >= FIRST_GRAPHIC)
        print_graphic(code);
    else
        print_text(code);
}

void heathkitH25::handle_escape(uint8_t code)
{
    _state = parseState::text;
    auto entry = find_entry(ESC_COMMANDS, code);
    if (entry == std::end(ESC_COMMANDS))
    {
        Debug_printf("H-25: ESC 0x%02X not supported\r\n", code);
        return;
    }
    (this->*entry->run)();
}

void heathkitH25::handle_csi(uint8_t code)
{
    if (code == '?' && _param_count == 0 && !_private_marker)
    {
        _private_marker = true;
        return;
    }

    if (code == ';' || (code >= '0' && code <= '9'))
    {
        if (!_param_open)
        {
            if (_param_count < MAX_PARAMS)
                _params[_param_count++] = 0;
            else
                _param_overflow = true;
        }
        _param_open = code != ';';
        if (_param_open && !_param_overflow)
        {
            uint16_t &value = _params[_param_count - 1];
            value = std::min<uint16_t>(999, value * 10 + (code - '0'));
        }
        return;
    }

    _state = parseState::text;
    if (code >= '@' && code <= '~')
        run_csi(code);
}

void heathkitH25::run_control(uint8_t code)
{
    auto entry = find_entry(CONTROL_COMMANDS, static_cast<controlCode>(code));
    if (entry != std::end(CONTROL_COMMANDS))
        (this->*entry->run)();
}

void heathkitH25::run_csi(uint8_t code)
{
    auto entry = std::find_if(std::begin(CSI_COMMANDS), std::end(CSI_COMMANDS),
                              [this, code](const csiCommand &command) {
                                  return command.code == code &&
                                         command.privateMarker == _private_marker;
                              });
    if (entry == std::end(CSI_COMMANDS) || _param_overflow)
    {
        Debug_printf("H-25: ESC [ %c not supported\r\n", code);
        return;
    }
    (this->*entry->run)();
}

uint16_t heathkitH25::param(size_t index) const
{
    return index < _param_count ? _params[index] : 0;
}

template <size_t SIZE>
void heathkitH25::store_params(std::bitset<SIZE> &stops, bool value) const
{
    for (size_t idx = 0; idx < _param_count; idx++)
    {
        if (_params[idx] > 0 && _params[idx] < SIZE)
            stops.set(_params[idx], value);
    }
}

void heathkitH25::set_every_eighth_column()
{
    _settings.tabColumns.reset();
    for (size_t column = 9; column <= MAX_COLUMNS; column += 8)
        _settings.tabColumns.set(column);
}

void heathkitH25::horizontal_tab()
{
    for (size_t stop = current_column() + 1; stop <= MAX_COLUMNS; stop++)
    {
        if (!_settings.tabColumns[stop])
            continue;
        double target = (stop - 1) * _settings.pitchWidth;
        if (target + charWidth > _settings.rightMarginX + MARGIN_SLACK)
            return;
        move_right(target - pdf_X);
        pdf_X = target;
        return;
    }
}

void heathkitH25::vertical_tab()
{
    unsigned line = current_line();
    for (unsigned stop = line + 1; stop <= last_line(); stop++)
    {
        if (_settings.tabLines[stop])
        {
            move_lines(stop - line);
            return;
        }
    }
    form_feed();
}

void heathkitH25::form_feed()
{
    // a form feed at the top of an empty form would only add a blank page
    if (!_page_has_ink && current_line() <= 1)
        return;

    pdf_end_page();
    pdf_dY = 0.;
    pdf_new_page();
    start_page();
}

void heathkitH25::shift_out()
{
    _double_width = true;
    apply_geometry();
}

void heathkitH25::head_home()
{
    if (pdf_X == 0.)
        return;
    fprintf(_file, ")]TJ 0 0 Td [(");
    pdf_X = 0.;
}

void heathkitH25::reverse_line_feed()
{
    if (current_line() > 1)
        move_lines(-1);
}

void heathkitH25::start_escape()
{
    _state = parseState::escape;
}

void heathkitH25::reset_to_defaults()
{
    reset_settings();
    _double_width = false;
    head_home();
    apply_geometry();
}

void heathkitH25::set_tab_here()
{
    if (current_column() <= MAX_COLUMNS)
        _settings.tabColumns.set(current_column());
}

void heathkitH25::clear_all_tabs()
{
    _settings.tabColumns.reset();
}

void heathkitH25::set_vertical_tab_here()
{
    if (current_line() <= MAX_LINES)
        _settings.tabLines.set(current_line());
}

void heathkitH25::start_csi()
{
    _state = parseState::csi;
    _params.fill(0);
    _param_count = 0;
    _param_open = false;
    _param_overflow = false;
    _private_marker = false;
}

void heathkitH25::csi_graphics()
{
    if (param(0) == 10)
        _settings.graphics = true;
    else if (param(0) == 11)
        _settings.graphics = false;
}

void heathkitH25::csi_discard()
{
    if (param(0) != 7)
        return;
    _settings.endMode = lineEnd::discard;
    apply_geometry();
}

void heathkitH25::csi_wrap()
{
    if (param(0) != 7)
        return;
    _settings.endMode = lineEnd::wrap;
    apply_geometry();
}

void heathkitH25::csi_pitch()
{
    if (param(0) >= std::size(PITCH_WIDTHS))
        return;
    _settings.pitchWidth = PITCH_WIDTHS[param(0)];
    apply_geometry();
}

void heathkitH25::csi_line_spacing()
{
    if (param(0) >= std::size(LINE_SPACINGS))
        return;
    _settings.lineSpacing = LINE_SPACINGS[param(0)];
    apply_geometry();
}

void heathkitH25::csi_clear_tab()
{
    if (param(0) == 0 && current_column() <= MAX_COLUMNS)
        _settings.tabColumns.reset(current_column());
    else if (param(0) == 2 || param(0) == 3)
        _settings.tabColumns.reset();
}

void heathkitH25::csi_tab_every_eighth()
{
    set_every_eighth_column();
}

void heathkitH25::csi_set_tabs()
{
    store_params(_settings.tabColumns, true);
}

void heathkitH25::csi_clear_tabs()
{
    store_params(_settings.tabColumns, false);
}

void heathkitH25::csi_clear_vertical_tab()
{
    if (param(0) == 0 && current_line() <= MAX_LINES)
        _settings.tabLines.reset(current_line());
    else if (param(0) == 2 || param(0) == 3)
        _settings.tabLines.reset();
    else if (param(0) == 4)
    {
        _settings.tabLines.set();
        _settings.tabLines.reset(0);
    }
}

void heathkitH25::csi_set_vertical_tabs()
{
    store_params(_settings.tabLines, true);
}

void heathkitH25::csi_clear_vertical_tabs()
{
    store_params(_settings.tabLines, false);
}

void heathkitH25::csi_skip_fold()
{
    if (param(0) >= std::size(SKIP_LINES))
        return;
    _settings.skipLines = SKIP_LINES[param(0)];
    apply_geometry();
}

// ESC [ ; Pn s: the right margin at column Pn; the left margin is always column 1.
void heathkitH25::csi_right_margin()
{
    double margin = param(1) * _settings.pitchWidth;
    _settings.rightMarginX = margin <= 0. ? LINE_WIDTH : std::min(margin, LINE_WIDTH);
    apply_geometry();
}

// The emulator prints each byte as it arrives, so there is no buffer to clear.
void heathkitH25::csi_clear_buffer()
{
}

// Takes effect at the next form.
void heathkitH25::csi_form_length()
{
    if (param(0) >= std::size(FORM_HEIGHTS))
        return;
    _settings.formHeight = FORM_HEIGHTS[param(0)];
    apply_geometry();
}
