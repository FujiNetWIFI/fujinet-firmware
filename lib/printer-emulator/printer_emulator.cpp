#include "printer_emulator.h"

#include "../../include/debug.h"
#include "../../include/atascii.h"

#include "fsFlash.h"
#include "ipp_printer.h"

#include "../config/fnConfig.h"
#include "esp_timer.h"

#define PRINTER_OUTFILE "/paper"

void printer_emu::initPrinter(FileSystem *fs)
{
    _FS = fs;
    _outputMutex = xSemaphoreCreateMutex();
    if (_paper_type == PDF && _outputMutex != nullptr)
    {
        _monitorStop = false;
        _idleMonitorRunning = true;
        BaseType_t result = xTaskCreate(idle_monitor_task, "printerIdle", 6144, this, 1, &_idleMonitorTaskHandle);
        if (result != pdPASS)
        {
            _idleMonitorTaskHandle = nullptr;
            _idleMonitorRunning = false;
            Debug_println("IPP: unable to start printer idle monitor; auto-forwarding unavailable");
        }
        else
        {
            Debug_printf("IPP: printer idle monitor started (paper type %d)\r\n", (int)_paper_type);
        }
    }
    else if (_outputMutex == nullptr)
    {
        Debug_println("IPP: printer output mutex creation failed; auto-forwarding unavailable");
    }
}


// destructor must be specified for the base class even though it's virtual
printer_emu::~printer_emu()
{
    stopIdleMonitor();

    if (_outputMutex != nullptr)
        xSemaphoreTake(_outputMutex, portMAX_DELAY);

    if (_file != nullptr)
    {
        fclose(_file);
        _file = nullptr;
    }

    if (_outputMutex != nullptr)
    {
        xSemaphoreGive(_outputMutex);
        vSemaphoreDelete(_outputMutex);
        _outputMutex = nullptr;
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
    if (_outputMutex != nullptr)
        xSemaphoreTake(_outputMutex, portMAX_DELAY);

    is_printing = true;
    // Make sure the file has been initialized.
    if (_output_started == false)
    {
        Debug_printf("IPP: first printer data received (paper type %d, forwarding %s)\r\n",
                     (int)_paper_type, Config.get_ipp_enabled() ? "enabled" : "disabled");
        restart_output();
        if (_output_started == false)
        {
            is_printing = false;
            if (_outputMutex != nullptr)
                xSemaphoreGive(_outputMutex);
            return false;
        }
    }

    // Open output file for appending.
    _file = _FS->file_open(PRINTER_OUTFILE, "rb+"); // "rb+", not append mode, so seeks work
    if (_file == nullptr)
    {
        is_printing = false;
        if (_outputMutex != nullptr)
            xSemaphoreGive(_outputMutex);
        return false;
    }
    fseek(_file, 0, SEEK_END);

    bool result = process_buffer(linelen, aux1, aux2);

    fflush(_file);
    fclose(_file);
    _file = nullptr;
    is_printing = false;
    _lastProcessTimeUs = esp_timer_get_time();
    if (_outputMutex != nullptr)
        xSemaphoreGive(_outputMutex);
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
    if (_outputMutex != nullptr)
        xSemaphoreTake(_outputMutex, portMAX_DELAY);
    closeOutputInternal();
    FILE *readHandle = _FS->file_open(PRINTER_OUTFILE);
    if (_outputMutex != nullptr)
        xSemaphoreGive(_outputMutex);
    return readHandle;
}

// Closes the output file, giving the printer emulators a chance to provide closing output.
void printer_emu::closeOutput()
{
    flush_cpm();

    if (_outputMutex != nullptr)
        xSemaphoreTake(_outputMutex, portMAX_DELAY);
    closeOutputInternal();
    if (_outputMutex != nullptr)
        xSemaphoreGive(_outputMutex);
}

// Closes and deletes the output file on the filesystem the printer writes to (SD or flash)
success_is_true printer_emu::removeOutput()
{
    closeOutput();
    return _FS->remove(PRINTER_OUTFILE);
}

void printer_emu::stopIdleMonitor()
{
    _monitorStop = true;
    if (_idleMonitorTaskHandle != nullptr)
    {
        xTaskNotifyGive(_idleMonitorTaskHandle);
        while (_idleMonitorRunning)
            vTaskDelay(pdMS_TO_TICKS(10));
    }
}

void printer_emu::closeOutputInternal()
{
    if (_output_started == false)
        return;

    if (_file == nullptr)
    {
        _file = _FS->file_open(PRINTER_OUTFILE, "rb+");
        if (_file == nullptr)
            return;
        fseek(_file, 0, SEEK_END);
    }

    pre_close_file();
    fflush(_file);
    fclose(_file);
    _file = nullptr;
    _output_started = false;

    // Send PDF files to IPP
    if (_paper_type == PDF )
        ipp_submit_print_job(_FS, PRINTER_OUTFILE, _paper_type);
}

void printer_emu::closeOutputIfIdle()
{
    if (_outputMutex == nullptr || xSemaphoreTake(_outputMutex, 0) != pdTRUE)
        return;

    const uint64_t now = esp_timer_get_time();
    if (!_monitorStop && Config.get_ipp_enabled() && _output_started &&
        !is_printing && _lastProcessTimeUs != 0 &&
        now - _lastProcessTimeUs >= 2000000ULL)
    {
        Debug_println("Printer idle timeout reached; forwarding completed file to IPP");
        closeOutputInternal();
    }

    xSemaphoreGive(_outputMutex);
}

void printer_emu::idle_monitor_task(void *arg)
{
    printer_emu *printer = static_cast<printer_emu *>(arg);
    while (!printer->_monitorStop)
    {
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(250));
        if (printer->_monitorStop)
            break;
        printer->closeOutputIfIdle();
    }
    printer->_idleMonitorTaskHandle = nullptr;
    printer->_idleMonitorRunning = false;
    vTaskDelete(nullptr);
}

void printer_emu::restart_output()
{
    _output_started = false;
    if (_file != nullptr)
        fclose(_file);
    _file = _FS->file_open(PRINTER_OUTFILE, "wb"); // This should create/truncate the file
    if (_file != nullptr)
    {
        post_new_file();
        fflush(_file);
        fclose(_file);
        _file = nullptr;
        _output_started = true;
        Debug_println("Printer output file initialized");
    }
    else
    {
        Debug_println("Error opening printer file");
    }
}
