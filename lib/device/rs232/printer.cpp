#ifdef BUILD_RS232

#include "printer.h"

#include <cstring>

#include "../../include/debug.h"
#include "fnSystem.h"
#include "fnConfig.h"

#include "file_printer.h"
#include "html_printer.h"
#include "atari_820.h"
#include "atari_822.h"
#include "atari_825.h"
#include "svg_plotter.h"
#include "atari_1020.h"
#include "atari_1025.h"
#include "atari_1027.h"
#include "atari_1029.h"
#include "epson_80.h"
#include "epson_tps.h"
#include "atari_xmm801.h"
#include "atari_xdm121.h"
#include "okimate_10.h"
#include "png_printer.h"
#include "heathkit_h25.h"

#include <string_view>

constexpr const char * const rs232Printer::printer_model_str[PRINTER_INVALID];

static_assert(std::string_view(heathkitH25::MODEL_NAME) ==
              rs232Printer::printer_model_str[rs232Printer::PRINTER_HEATHKIT_H25]);

rs232Printer::~rs232Printer()
{
    delete _pptr;
    _pptr = nullptr;
}

// write for W commands
void rs232Printer::rs232_write(const std::optional<ByteBuffer>& data)
{
    if (!data || data->empty())
    {
        SYSTEM_BUS.transaction_error();
        return;
    }

    size_t len = data->size();
    memcpy(_pptr->provideBuffer(), data->data(), len);

    if (_pptr->process(len, 0, 0))
        SYSTEM_BUS.transaction_success();
    else
        SYSTEM_BUS.transaction_error();
}

/**
 * Print from CP/M, collected into records by the printer emulator.
 */
void rs232Printer::print_from_cpm(uint8_t c)
{
    _last_ms = fnSystem.millis();
    _pptr->cpm_putc(c);
}

// Status
void rs232Printer::rs232_status(FujiStatusReq reqType)
{
    /*
  STATUS frame per the 400/800 OS ROM Manual
  Command Status
  Aux 1 Byte (typo says AUX2 uint8_t)
  Timeout
  Unused

  OS ROM Manual continues on Command Status uint8_t:
  bit 0 - invalid command frame
  bit 1 - invalid data frame
  bit 7 - intelligent controller (normally 0)

  STATUS frame per Atari 820 service manual
  The printer controller will return a data frame to the computer
  reflecting the status. The STATUS DATA frame is shown below:
  DONE/ERROR FLAG
  AUX. BYTE 1 from last WRITE COMMAND
  DATA WRITE TIMEOUT
  CHECKSUM
  The FLAG uint8_t contains information relating to the most recent
  command prior to the status request and some controller constants.
  The DATA WRITE Timeout equals the maximum time to print a
  line of data assuming worst case controller produced Timeout
  delay. This Timeout is associated with printer timeout
  discussed earlier.
*/
    uint8_t status[4];

    status[0] = 0;
    status[1] = _lastaux1;
    status[2] = 5;
    status[3] = 0;

    SYSTEM_BUS.transaction_send(status, sizeof(status), false);
}

void rs232Printer::set_printer_type(rs232Printer::printer_type printer_type)
{
    // Destroy any current printer emu object
    if (_pptr != nullptr)
    {
        delete _pptr;
    }

    _ptype = printer_type;
    switch (printer_type)
    {
    case PRINTER_FILE_RAW:
        _pptr = new filePrinter(RAW);
        break;
    case PRINTER_FILE_TRIM:
        _pptr = new filePrinter;
        break;
    case PRINTER_FILE_ASCII:
        _pptr = new filePrinter(ASCII);
        break;
    case PRINTER_ATARI_820:
        _pptr = new atari820;
        break;
    case PRINTER_ATARI_822:
        _pptr = new atari822;
        break;
    case PRINTER_ATARI_825:
        _pptr = new atari825;
        break;
    case PRINTER_ATARI_1020:
        _pptr = new atari1020;
        break;
    case PRINTER_ATARI_1025:
        _pptr = new atari1025;
        break;
    case PRINTER_ATARI_1027:
        _pptr = new atari1027;
        break;
    case PRINTER_ATARI_1029:
        _pptr = new atari1029;
        break;
    case PRINTER_ATARI_XMM801:
        _pptr = new xmm801;
        break;
    case PRINTER_ATARI_XDM121:
        _pptr = new xdm121;
        break;
    case PRINTER_EPSON:
        _pptr = new epson80;
        break;
    case PRINTER_EPSON_PRINTSHOP:
        _pptr = new epsonTPS;
        break;
    case PRINTER_OKIMATE10:
        _pptr = new okimate10;
        break;
    case PRINTER_PNG:
        _pptr = new pngPrinter;
        break;
    case PRINTER_HTML:
        _pptr = new htmlPrinter;
        break;
    case PRINTER_HTML_ATASCII:
        _pptr = new htmlPrinter(HTML_ATASCII);
        break;
    case PRINTER_HEATHKIT_H25:
        _pptr = new heathkitH25;
        break;
    default:
        _pptr = new filePrinter;
        _ptype = PRINTER_FILE_TRIM;
        break;
    }

    _pptr->setEOL('\r');
    _pptr->setTranslate850(true);
    _pptr->initPrinter(_storage);
}

// Constructor just sets a default printer type
rs232Printer::rs232Printer(FileSystem *filesystem, printer_type print_type)
{
    _storage = filesystem;
    set_printer_type(print_type);
}

void rs232Printer::shutdown()
{
    if (_pptr != nullptr)
        _pptr->closeOutput();
}
/* Returns a printer type given a string model name
*/
rs232Printer::printer_type rs232Printer::match_modelname(const std::string &model_name)
{
    const char *models[PRINTER_INVALID] =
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
            "HTML ATASCII printer",
            "Heathkit H-25"};
    int i;
    for (i = 0; i < PRINTER_INVALID; i++)
        if (model_name.compare(models[i]) == 0)
            break;

    return (printer_type)i;
}

// Process command
void rs232Printer::rs232_process(const FujiBusPacket &packet)
{
    if (!Config.get_printer_enabled())
    {
        Debug_println("rs232Printer::disabled, ignoring");
    }
    else
    {
        switch (packet.command())
        {
        case CMD::PRINTER_PUT: // Needed by A822 for graphics mode printing
        case CMD::PRINTER_WRITE:
            _last_ms = fnSystem.millis();
            SYSTEM_BUS.transaction_accept(TRANS_STATE::NO_GET);
            rs232_write(packet.data());
            break;
        case CMD::PRINTER_STATUS:
            if (packet.paramCount() < 1) {
                Debug_printv("Insufficient status paramaters: %d", packet.paramCount());
                SYSTEM_BUS.transaction_error();
            }
            else
            {
                _last_ms = fnSystem.millis();
                SYSTEM_BUS.transaction_accept(TRANS_STATE::NO_GET);
                rs232_status(static_cast<FujiStatusReq>(packet.param(0)));
            }
            break;
        default:
            SYSTEM_BUS.transaction_error();
        }
    }
}

#endif /* BUILD_RS232 */
