#ifdef BUILD_ATARI
#ifndef ATARI_PRINTER_H
#define ATARI_PRINTER_H

#include <string>

#include "bus.h"
#include "printer_emulator.h"
#include "fnFS.h"

#ifdef ESP_PLATFORM
#include <esp_timer.h>
#endif

#define PRINTER_UNSUPPORTED "Unsupported"

class sioPrinter : public virtualDevice
{
protected:
    // SIO THINGS
    uint8_t _buffer[40];
    void sio_write(uint8_t aux1, uint8_t aux2);
    void sio_status(const FujiSIOPacket &packet) override;
    void sio_process(const FujiSIOPacket &packet) override;
    void shutdown() override;

    printer_emu *_pptr = nullptr;
    FileSystem *_storage = nullptr;

#ifdef ESP_PLATFORM
    esp_timer_handle_t _print_timer = nullptr;
#endif

    time_t _last_ms = 0;
    uint8_t _lastaux1;
    uint8_t _lastaux2;

public:

#ifdef ESP_PLATFORM
    static void on_print_timeout(void *args);
    void reset_print_timer();
#endif

    // todo: reconcile printer_type with paper_t
    enum printer_type
    {
        PRINTER_FILE_RAW = 0,
        PRINTER_FILE_TRIM,
        PRINTER_FILE_ASCII,
        PRINTER_ATARI_820,
        PRINTER_ATARI_822,
        PRINTER_ATARI_825,
        PRINTER_ATARI_1020,
        PRINTER_ATARI_1025,
        PRINTER_ATARI_1027,
        PRINTER_ATARI_1029,
        PRINTER_ATARI_XMM801,
        PRINTER_ATARI_XDM121,
        PRINTER_EPSON,
        PRINTER_EPSON_PRINTSHOP,
        PRINTER_OKIMATE10,
        PRINTER_PNG,
        PRINTER_HTML,
        PRINTER_HTML_ATASCII,
        PRINTER_INVALID
    };

public:
    constexpr static const char * const printer_model_str[PRINTER_INVALID]
    {
        "file printer (RAW)",
        "file printer (TRIM)",
        "file printer (ASCII)",
        "Atari 820",
        "Atari 822",
        "Atari 825",
        "Atari 1020",
        "Atari 1025",
        "Atari 1027",
        "Atari 1029",
        "Atari XMM801",
        "Atari XDM121",
        "Epson 80",
        "Epson PrintShop",
        "Okimate 10",
        "GRANTIC",
        "HTML printer",
        "HTML ATASCII printer"
    };


    sioPrinter(FileSystem *filesystem, printer_type printer_type = PRINTER_FILE_TRIM);
    ~sioPrinter();

    static printer_type match_modelname(std::string model_name);
    void set_printer_type(printer_type printer_type);
    void reset_printer() { set_printer_type(_ptype); };
    time_t lastPrintTime() { return _last_ms; };
    void print_from_cpm(uint8_t c);

    printer_emu *getPrinterPtr() { return _pptr; };


private:
    static constexpr uint64_t PRINT_IDLE_TIMEOUT_US = 3000000ULL;
    printer_type _ptype;
};


#endif // guard
#endif
