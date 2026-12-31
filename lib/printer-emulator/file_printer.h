#ifndef FILE_PRINTER_H
#define FILE_PRINTER_H

#include "printer.h"

#include "printer_emulator.h"

class filePrinter : public printer_emu
{
    virtual bool process_buffer(uint16_t linelen, uint8_t aux1, uint8_t aux2) override;
    virtual void post_new_file() override {};
    virtual void pre_close_file() override {};

public:
    filePrinter(paper_t ptype=TRIM) { _paper_type = ptype; };

    const char *modelname()  override 
    { 
        if (_paper_type == ASCII)
        {
            #ifdef BUILD_ATARI
                return sioPrinter::printer_model_str[sioPrinter::PRINTER_FILE_ASCII];
            #elif BUILD_CBM
                return iecPrinter::printer_model_str[iecPrinter::PRINTER_FILE_ASCII];
            #elif BUILD_APPLE
                return iwmPrinter::printer_model_str[iwmPrinter::PRINTER_FILE_ASCII];
            #elif BUILD_ADAM
                return adamPrinter::printer_model_str[adamPrinter::PRINTER_FILE_ASCII];
            #elif BUILD_RC2014
                return rc2014Printer::printer_model_str[rc2014Printer::PRINTER_FILE_ASCII];
            #elif NEW_TARGET
                return adamPrinter::printer_model_str[adamPrinter::PRINTER_FILE_ASCII];
            #elif BUILD_RS232
                return rs232Printer::printer_model_str[rs232Printer::PRINTER_FILE_ASCII];
            #else
                return PRINTER_UNSUPPORTED;
            #endif
        }
        else if (_paper_type == RAW)
        {
            #ifdef BUILD_ATARI
                return sioPrinter::printer_model_str[sioPrinter::PRINTER_FILE_RAW];
            #elif BUILD_CBM
                return iecPrinter::printer_model_str[iecPrinter::PRINTER_FILE_RAW];
            #elif BUILD_APPLE
                return iwmPrinter::printer_model_str[iwmPrinter::PRINTER_FILE_RAW];
            #elif BUILD_ADAM
                return adamPrinter::printer_model_str[adamPrinter::PRINTER_FILE_RAW];
            #elif BUILD_RC2014
                return rc2014Printer::printer_model_str[rc2014Printer::PRINTER_FILE_RAW];
            #elif NEW_TARGET
                return adamPrinter::printer_model_str[adamPrinter::PRINTER_FILE_RAW];
            #elif BUILD_RS232
                return rs232Printer::printer_model_str[rs232Printer::PRINTER_FILE_RAW];
            #else
                return PRINTER_UNSUPPORTED;
            #endif
        }
        else
        {
            #ifdef BUILD_ATARI
                return sioPrinter::printer_model_str[sioPrinter::PRINTER_FILE_TRIM];
            #elif BUILD_CBM
                return iecPrinter::printer_model_str[iecPrinter::PRINTER_FILE_TRIM];
            #elif BUILD_APPLE
                return iwmPrinter::printer_model_str[iwmPrinter::PRINTER_FILE_TRIM];
            #elif BUILD_ADAM
                return adamPrinter::printer_model_str[adamPrinter::PRINTER_FILE_TRIM];
            #elif BUILD_RC2014
                return rc2014Printer::printer_model_str[rc2014Printer::PRINTER_FILE_TRIM];
            #elif NEW_TARGET
                return adamPrinter::printer_model_str[adamPrinter::PRINTER_FILE_TRIM];
            #elif BUILD_RS232
                return rs232Printer::printer_model_str[rs232Printer::PRINTER_FILE_TRIM];
            #else
                return PRINTER_UNSUPPORTED;
            #endif
        }

    };
};

#endif
