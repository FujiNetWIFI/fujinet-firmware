#include "printer_emulator.h"

#include <chrono>
#include "../../include/debug.h"
#include "../../include/atascii.h"

#include "fsFlash.h"
#include "ipp_printer.h"

#define PRINTER_OUTFILE "/paper"

printer_emu *printer_emu::active_printer = nullptr;

void printer_emu::initPrinter(FileSystem *fs, bool ippEnabled, std::string ippEndpoint)
{
    _FS = fs;
    ipp_endpoint = std::move(ippEndpoint);
    ipp_enabled = ippEnabled;
}

// destructor must be specified for the base class even though it's virtual
printer_emu::~printer_emu()
{
    if(_file != nullptr)
    {
        fclose(_file);
        _file = nullptr;
    }
    if (active_printer == this) active_printer = nullptr;
}

printer_emu::printer_emu()
{
    active_printer = this;
}

void printer_emu::reset_print_timer()
{
    using namespace std::chrono;
    _print_timer = PRINT_IDLE_TIMEOUT_MS + 
        duration_cast<milliseconds>(
            steady_clock::now().time_since_epoch()).count();
}

void printer_emu::on_print_timeout()
{
    closeOutput(true);
}

void printer_emu::service()
{
    using namespace std::chrono;
    uint64_t nowTime = duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
    if (_print_timer > 0 && _print_timer < nowTime) {
        _print_timer = 0;
        on_print_timeout();
    }
}

// Copy contents of given file to the current printer output file
// Assumes source file is in FLASH
size_t printer_emu::copy_file_to_output(const char *filename)
{
#define PRINTER_FILE_COPY_BUFLEN 2048

    FILE * fInput = fsFlash.file_open(filename);

    if (fInput == nullptr)
    {
        Debug_printf("Failed to open printer concatenation file: '%s'\r\n", filename);
        return 0;
    }

    // Copy the file content in chunks
    uint8_t *buf = (uint8_t *)malloc(PRINTER_FILE_COPY_BUFLEN);
    size_t total = 0, count = 0;
    do
    {
        count = fread(buf, 1, PRINTER_FILE_COPY_BUFLEN, fInput);
        total += fwrite(buf, 1, count, _file);
    } while (count > 0);
    fclose(fInput);

    free(buf);

    return total;
}


size_t printer_emu::getOutputSize()
{
    file_size_t size = _file != nullptr ? FileSystem::filesize(_file) : _FS->filesize(PRINTER_OUTFILE);
    size_t out = 0;

    return size.to(&out).is_success() ? out : 0;
}

// All the work is done here in the derived classes. Open and close the output file before proceeding
bool printer_emu::process(uint8_t linelen, uint8_t aux1, uint8_t aux2)
{
    is_printing=true;
    // Make sure the file has been initialized
    if(_output_started == false)
    {
        restart_output();
        // Make sure that worked...
        if(_output_started == false)
            return false;
    }

    // Open output file for appending
    _file = _FS->file_open(PRINTER_OUTFILE, "rb+"); // "rb+", not append mode, so seeks work
    fseek(_file, 0, SEEK_END); // Make sure we're at the end of the file in case the emulator code expects that

    bool result = process_buffer(linelen, aux1, aux2);

    fflush(_file);
    fclose(_file);
    _file = nullptr;

    is_printing=false;
    reset_print_timer();
    return result;
}

void printer_emu::cpm_putc(uint8_t character)
{
    buffer[_cpm_len++] = character;

    if (character == 0x0D || character == 0x0A || character == ATASCII_EOL || _cpm_len == CPM_RECORD_LEN)
        flush_cpm();
}

void printer_emu::flush_cpm()
{
    if (_cpm_len == 0)
        return;

    size_t len = _cpm_len;
    _cpm_len = 0;
    process(len, 0, 0);
}

// Closes the output file and provides an open read handle to it afterwards
FILE * printer_emu::closeOutputAndProvideReadHandle()
{
    closeOutput();
    return _FS->file_open(PRINTER_OUTFILE);
}

// Closes the output file, giving the printer emulators a chance to provide closing output
void printer_emu::closeOutput(bool sendToPrinter)
{
    flush_cpm();

    // Assume there's nothing to do if output hasn't been started
    if (_output_started == false)
        return;

    // Give printer emulator chance to finish output
    if(_file == nullptr)
    {
        _file = _FS->file_open(PRINTER_OUTFILE, "rb+"); // Seeks don't work right if we use "append" mode - use "rb+"
        if (_file == nullptr)
            return;
        fseek(_file, 0, SEEK_END);
    }

    pre_close_file();

    // Close the file    
    fflush(_file);
    fclose(_file);
    _file = nullptr;
    _output_started = false;

    // Send PDF files to IPP
    if ( sendToPrinter && _paper_type == PDF && ipp_enabled)
        ipp_submit_print_job(_FS, PRINTER_OUTFILE, _paper_type, ipp_endpoint);
}

// Closes and deletes the output file on the filesystem the printer writes to (SD or flash)
success_is_true printer_emu::removeOutput()
{
    closeOutput();
    return _FS->remove(PRINTER_OUTFILE);
}

void printer_emu::restart_output()
{
    _output_started = false;
    if(_file != nullptr)
        fclose(_file);
    _file = _FS->file_open(PRINTER_OUTFILE, "wb"); // This should create/truncate the file
    if (_file != nullptr)
    {
        Debug_println("Printer output file initialized");
        post_new_file();
        fclose(_file);
        _file = nullptr;
        _output_started = true;
    }
    else
    {
        Debug_println("Error opening printer file");
    }
}
