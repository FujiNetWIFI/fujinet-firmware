#ifndef XMM801_H
#define XMM801_H

#include "printer.h"

#include "epson_80.h"

class xmm801 : public epson80
{
protected:
    // intl array copied from atari_1025.h - maybe better to make it a static const array of printer.h (the SIO device?)
    const uint8_t intlchar[32] = {225, 249, 209, 201, 231, 244, 242, 236, 163, 239, 252, 228, 214, 250, 243, 246, 220, 226, 251, 238, 233, 232, 241, 234, 229, 224, 197, 0, 0xa0 + 28, 0xa0 + 29, 0xa0 + 30, 0xa0 + 31};
    bool intlFlag = false;
    virtual void pdf_handle_char(uint16_t c, uint8_t aux1, uint8_t aux2) override;
    // its own pdf_handle_char() draws international characters below 32: keep the default
    virtual bool pdf_will_print(uint16_t) const override { return true; }
    virtual void post_new_file() override; 

public:
    const char *modelname()  override 
    { 
        #ifdef BUILD_ATARI
            return sioPrinter::printer_model_str[sioPrinter::PRINTER_ATARI_XMM801];
        #elif BUILD_CBM
            return iecPrinter::printer_model_str[iecPrinter::PRINTER_ATARI_XMM801];
        #elif BUILD_ADAM
            return adamPrinter::printer_model_str[adamPrinter::PRINTER_ATARI_XMM801];
        #elif NEW_TARGET
            return adamPrinter::printer_model_str[adamPrinter::PRINTER_ATARI_XMM801];
        #elif BUILD_RS232
            return rs232Printer::printer_model_str[rs232Printer::PRINTER_ATARI_XMM801];
        #else
            return PRINTER_UNSUPPORTED;
        #endif
    };
};

#endif