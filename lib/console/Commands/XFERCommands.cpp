#include "XFERCommands.h"

#include <cstring>
#include <cerrno>
#include <cstdarg>
#include <stdio.h>
#include <stdlib.h>
#include <dirent.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/syslimits.h>
#include <esp_log.h>
#include <esp_rom_crc.h>
#include <driver/uart.h>
#include <iostream>
#include <sstream>
#include <sys/fcntl.h>

#include "string_utils.h"

#include "../Console.h"
#include "../Helpers/PWDHelpers.h"

char *canonicalize_file_name(const char *path);

static int drop_log(const char *, va_list)
{
    return 0;
}

// Keeps log lines out of a transfer, which shares the port with them
class LogMute
{
public:
    explicit LogMute(ESP32Console::Console &console)
        : console_(console), log_output_(esp_log_set_vprintf(drop_log))
    {
        console_.mute();
    }

    ~LogMute()
    {
        // The last reply has to be out before the next log line
        fflush(stdout);
        console_.unmute();
        esp_log_set_vprintf(log_output_);
    }

    LogMute(const LogMute &) = delete;
    LogMute &operator=(const LogMute &) = delete;

private:
    ESP32Console::Console &console_;
    vprintf_like_t log_output_;
};

std::string read_until(char delimiter)
{
    uint8_t byte = 0;
    std::string response;
    while (byte != delimiter)
    {
        size_t size = 0;
        uart_get_buffered_data_len((uart_port_t)CONSOLE_UART, &size);
        if (size > 0)
        {
            int result = uart_read_bytes((uart_port_t)CONSOLE_UART, &byte, 1, MAX_READ_WAIT_TICKS);
            if (result < 1)
            {
                fprintf(stdout, "3 Error: Response Timeout\r\n");
                return "";
            }

            if (byte != delimiter)
                response.push_back(byte);
        }
    }
    return response;
}

static int rx(ESP32Console::Console &console, int argc, char **argv)
{
    // rx {filename}
    if (argc != 2)
    {
        fprintf(stderr, "rx {filename}\r\n");
        return EXIT_SUCCESS;
    }

    LogMute log_mute(console);

    char filename[PATH_MAX];
    ESP32Console::console_realpath(argv[1], filename);

    // get file size and checksum
    std::string s = read_until(' ');
    int size = atoi(s.c_str());
    std::string src_checksum = read_until('\n');

    FILE *file = fopen(filename, "w");
    if (file == nullptr)
    {
        fprintf(stdout, "2 Error: Can't open file!\r\n");
        return 2;
    }

    // Receive File
    int count = 0;
    uint8_t byte = 0;
    int dest_checksum = 0;
    while (count < size)
    {
        size_t size = 0;
        uart_get_buffered_data_len((uart_port_t)CONSOLE_UART, &size);
        if (size > 0)
        {
            int result = uart_read_bytes((uart_port_t)CONSOLE_UART, &byte, 1, MAX_READ_WAIT_TICKS);
            if (result < 1)
                break;

            fprintf(file, "%c", byte);

            // Calculate checksum
            dest_checksum = esp_rom_crc32_le(dest_checksum, &byte, 1);
            count++;
        }
    }
    fclose(file);

    // Check checksum
    std::ostringstream ss;
    ss << std::hex << dest_checksum;
    std::string dest_checksum_str = ss.str();
    if ( !mstr::compare(dest_checksum_str, src_checksum) )
    {
        fprintf(stdout, "2 Error: Checksum mismatch!\r\n");
        return 2;
    }

    fprintf(stdout, "0 OK\r\n");
    return EXIT_SUCCESS;
}

static int tx(ESP32Console::Console &console, int argc, char **argv)
{
    // tx {filename}
    if (argc != 2)
    {
        fprintf(stderr, "tx {filename}\r\n");
        return EXIT_SUCCESS;
    }

    LogMute log_mute(console);

    // Get file size
    char filename[PATH_MAX];
    ESP32Console::console_realpath(argv[1], filename);
    struct stat file_stat;
    stat(filename, &file_stat);
    int size = file_stat.st_size;

    // Receive File
    uint8_t buffer[256];
    int bytesRead = 0;

    // Calculate checksum
    int src_checksum = 0;
    FILE *file = fopen(filename, "r");
    if (file == nullptr)
    {
        fprintf(stdout, "2 Error: Can't open file!\r\n");
        return 2;
    }
    else
    {
        // Read file 256 bytes at a time and calculate checksum
        while ((bytesRead = fread(buffer, 1, 256, file)) > 0)
        {
            src_checksum = esp_rom_crc32_le(src_checksum, buffer, bytesRead);
        }
        fseek(file, 0, SEEK_SET);
    }

    // Send size and checksum
    fprintf(stdout, "%d %8x\r\n", size, src_checksum);

    // Send file 256 bytes at a time
    while ((bytesRead = fread(buffer, 1, 256, file)) > 0)
    {
        // print buffer bytes
        for (int i = 0; i < bytesRead; i++) {
            fprintf(stdout, "%c", buffer[i]);
        }
    }
    fclose(file);

    // End file data with CRLF
    fprintf(stdout, "\r\n");

    // Read response
    std::string response = read_until('\n');

    if (!mstr::startsWith(response, "0 OK"))
    {
        fprintf(stdout, "2 Error: %s\r\n", response.c_str());
        return 2;
    }

    return EXIT_SUCCESS;
}


namespace ESP32Console::Commands
{
    const ConsoleCommandD getRXCommand(Console &console)
    {
        return ConsoleCommandD(
            "rx", [&console](int argc, char **argv) { return rx(console, argc, argv); },
            "Receive file");
    }

    const ConsoleCommandD getTXCommand(Console &console)
    {
        return ConsoleCommandD(
            "tx", [&console](int argc, char **argv) { return tx(console, argc, argv); },
            "Transmit file");
    }
}