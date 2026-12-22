#ifndef PRINTER_EMU_H
#define PRINTER_EMU_H

#include "fnFsSD.h"

// TODO: Combine html_printer.cpp/h and file_printer.cpp/h

// I think the way we're using this value is as a switch to tell the printer
// emulator what kind of output we expect or what kind of conversion to
// perform on the incoming data.  Maybe more clear if we called it
// output_type or output_conversion?
enum paper_t
{
    RAW,
    TRIM,
    ASCII,
    PDF,
    SVG,
    PNG,
    HTML,
    HTML_ATASCII
};

class printer_emu
{
private:
    bool _output_started = false;
// TRENT>
    uint64_t _print_timer = 0;
    static constexpr uint64_t PRINT_IDLE_TIMEOUT_MS = 5000;
    static constexpr uint64_t PRINT_IDLE_TIMEOUT_SEC = 4;
    std::string ipp_endpoint;
    bool ipp_enabled = false;
// <TRENT

protected:
    FileSystem *_FS = nullptr;
    FILE * _file = nullptr;
    paper_t _paper_type = RAW;
    bool _eol_bypass = false;

    // ATARI THINGS
    bool translate850 = false;  // default to sio printer
    uint8_t _eol = 0x9B; // default to atascii eol

    uint8_t buffer[320];

    // Longest record handed to process() from CP/M
    static constexpr size_t CPM_RECORD_LEN = 80;
    size_t _cpm_len = 0;

    // Called after a new printer output file is created (allows for providing header data)
    virtual void post_new_file()=0;

    // Called before a printer output file is closed to send to the user (allows for providing footer data)
    virtual void pre_close_file()=0;
    
    // Called to actually process the printer output from the Atari as uint8_ts
    virtual bool process_buffer(uint8_t linelen, uint8_t aux1, uint8_t aux2)=0;

    size_t copy_file_to_output(const char *filename);
    void restart_output();

    
// TRENT>
    void on_print_timeout();
    void reset_print_timer();
// <TRENT

public:

// TRENT>
    printer_emu();
    static printer_emu * active_printer;
    void service();
// <TRENT

    bool is_printing=false;
    
    // Destructor must be virtual to allow for proper cleanup of derived classes
    virtual ~printer_emu();

    void initPrinter(FileSystem *fs, bool ippEnabled = false, std::string ippEndpoint = "");

    void closeOutput(bool sendToPrinter = false);
    FILE * closeOutputAndProvideReadHandle();
    success_is_true removeOutput();

    bool process(uint8_t linelen, uint8_t aux1, uint8_t aux2);

    paper_t getPaperType() { return _paper_type; };

    uint8_t *provideBuffer() { return buffer; };

    // Collect CP/M printer bytes into a record, written at CR, LF, ATASCII EOL or a full record
    void cpm_putc(uint8_t character);
    void flush_cpm();

    void setPaper(paper_t ptype) { _paper_type = ptype; };

    virtual const char *modelname()=0;
    size_t getOutputSize();

    void setEOLBypass(bool t) { _eol_bypass = t; };

    bool getEOLBypass() { return _eol_bypass; }

    void setTranslate850(bool t) { translate850 = t; }

    bool getTranslate850() { return translate850; }

    void setEOL(uint8_t c) { _eol = c; }

    uint8_t getEOL() { return _eol; }
};

#endif // PRINTER_EMU_H
