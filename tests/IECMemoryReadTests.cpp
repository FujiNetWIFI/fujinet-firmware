#include <doctest/doctest.h>

#include <string>

#include "iec/drive.h"

namespace
{

// The command channel, as the bus uses it.
class CommandChannelDrive : public iecDrive
{
public:
    CommandChannelDrive() : iecDrive(8) { reset(); }

    // Sends the bytes of a command as PRINT#15 does.
    void send(const std::string &command)
    {
        listen(COMMAND_CHANNEL);
        for (char c : command)
        {
            REQUIRE(canWrite() > 0);
            write((uint8_t)c, false);
        }
        unlisten();
        task(); // runs it here, or in canRead(), depending on the hardware
    }

    // Reads to the byte that goes out with EOI, as INPUT#15 and GET#15 do.
    std::string reply()
    {
        std::string bytes;
        int8_t ready;
        talk(COMMAND_CHANNEL);
        do
        {
            ready = canRead();
            REQUIRE(ready > 0); // below 0 the bus waits, and here it would wait forever
            bytes += (char)read();
        } while (ready > 1);
        untalk();
        return bytes;
    }

private:
    static constexpr uint8_t COMMAND_CHANNEL = 0x6F; // secondary address 15
    using IECDevice::listen;
    using IECDevice::unlisten;
    using IECDevice::talk;
    using IECDevice::untalk;
    using IECDevice::canRead;
    using IECDevice::canWrite;
    using IECDevice::read;
    using IECDevice::write;
};

} // namespace

TEST_CASE("a memory read answers with the drive's memory")
{
    CommandChannelDrive drive;
    drive.send(std::string("M-W\x00\x03\x04GAME\r", 11));
    CHECK(drive.reply() == "00, OK,00,00\r");

    for (size_t count : {1, 4, 13, 127, 128, 200, 255})
    {
        CAPTURE(count);
        std::string expected = std::string("GAME").append(251, '\0').substr(0, count);
        for (std::string ending : {"\r", ""}) // a PRINT# that ends with ; sends no carriage return
        {
            CAPTURE(ending);
            drive.send(std::string("M-R\x00\x03", 5) + (char)count + ending);
            CHECK(drive.reply() == expected);
            CHECK(drive.reply() == "00, OK,00,00\r");
        }
    }
}
