#ifndef HEATHKIT_H25_H
#define HEATHKIT_H25_H

#include <array>
#include <bitset>
#include <cstdint>

#include "pdf_printer.h"

// Heathkit H-25 on 14 7/8 x 11 in fanfold, drawn with the Epson fonts:
// F1 for text, the FX9pins font for the graphics character set.
class heathkitH25 : public pdfPrinter
{
public:
    static constexpr const char MODEL_NAME[] = "Heathkit H-25";

    heathkitH25();

    const char *modelname() override { return MODEL_NAME; }

protected:
    void post_new_file() override;
    void pdf_clear_modes() override;
    void pdf_handle_char(uint16_t character, uint8_t aux1, uint8_t aux2) override;
    bool pdf_will_print(uint16_t character) const override;

private:
    static constexpr size_t MAX_PARAMS = 20;
    static constexpr size_t MAX_COLUMNS = 218; // 13.2 in at 16.5 cpi
    static constexpr size_t MAX_LINES = 112;   // 14 in at 8 lpi

    enum class parseState : uint8_t
    {
        text,
        escape,
        csi
    };

    enum class lineEnd : uint8_t
    {
        wrap,
        discard
    };

    enum class controlCode : uint8_t
    {
        horizontalTab = 0x09,
        verticalTab = 0x0B,
        formFeed = 0x0C,
        shiftOut = 0x0E,
        shiftIn = 0x0F,
        deviceControl4 = 0x14,
        escape = 0x1B
    };

    // What ESC c restores; kept from one document to the next.
    struct printerSettings
    {
        double pitchWidth;
        double lineSpacing;
        double formHeight;
        unsigned skipLines;
        double rightMarginX;
        lineEnd endMode;
        bool graphics;
        std::bitset<MAX_COLUMNS + 1> tabColumns;
        std::bitset<MAX_LINES + 1> tabLines;
    };

    struct fontState
    {
        uint8_t number;
        double size;
        double scale;
    };

    using handler = void (heathkitH25::*)();

    struct controlCommand
    {
        controlCode code;
        handler run;
    };

    struct escCommand
    {
        uint8_t code;
        handler run;
    };

    struct csiCommand
    {
        uint8_t code;
        bool privateMarker;
        handler run;
    };

    static const controlCommand CONTROL_COMMANDS[];
    static const escCommand ESC_COMMANDS[];
    static const csiCommand CSI_COMMANDS[];

    printerSettings _settings = {};
    bool _double_width = false;

    parseState _state = parseState::text;
    std::array<uint16_t, MAX_PARAMS> _params = {};
    size_t _param_count = 0;
    bool _param_open = false;
    bool _param_overflow = false;
    bool _private_marker = false;

    fontState _emitted = {};
    int _page_seen = -1;
    double _page_top_y = 0.;
    bool _page_has_ink = false;

    void reset_settings();
    void apply_geometry();
    void track_page();
    void start_page();

    void ensure_font(uint8_t number, double size, double scale);
    void move_right(double points);
    bool fits(double width) const;
    void print_text(uint8_t code);
    void print_graphic(uint8_t code);

    unsigned current_column() const;
    unsigned current_line() const;
    unsigned last_line() const;
    void move_lines(int lines);

    void handle_text(uint8_t code);
    void handle_escape(uint8_t code);
    void handle_csi(uint8_t code);
    void run_control(uint8_t code);
    void run_csi(uint8_t code);
    uint16_t param(size_t index) const;
    template <size_t SIZE> void store_params(std::bitset<SIZE> &stops, bool value) const;
    void set_every_eighth_column();

    // Control codes
    void horizontal_tab();
    void vertical_tab();
    void form_feed();
    void shift_out();
    void head_home();
    void reverse_line_feed();
    void start_escape();

    // ESC commands
    void reset_to_defaults();
    void set_tab_here();
    void clear_all_tabs();
    void set_vertical_tab_here();
    void start_csi();

    // ESC [ commands
    void csi_graphics();
    void csi_discard();
    void csi_wrap();
    void csi_pitch();
    void csi_line_spacing();
    void csi_clear_tab();
    void csi_tab_every_eighth();
    void csi_set_tabs();
    void csi_clear_tabs();
    void csi_clear_vertical_tab();
    void csi_set_vertical_tabs();
    void csi_clear_vertical_tabs();
    void csi_skip_fold();
    void csi_right_margin();
    void csi_clear_buffer();
    void csi_form_length();
};

#endif // HEATHKIT_H25_H
