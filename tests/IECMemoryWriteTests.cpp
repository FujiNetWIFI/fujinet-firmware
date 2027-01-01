#include <doctest/doctest.h>

#include <string>

#include "iec/drive.h"

namespace
{

// Keeps the command the bus side hands over instead of running it.
class CommandRecorder : public iecDrive
{
public:
    CommandRecorder() : iecDrive(8) { reset(); }

    // Sends the bytes of a command as PRINT#15 does, and returns the command to run.
    std::string received(const std::string &command)
    {
        listen(COMMAND_CHANNEL);
        for (char c : command)
        {
            REQUIRE(canWrite() > 0);
            write((uint8_t)c, false);
        }
        unlisten();
        task(); // hands it over here, or in canWrite(), depending on the hardware
        canWrite();
        return _received;
    }

    void execute(const char *command, uint8_t length) override
    {
        _received.assign(command, length);
    }

private:
    static constexpr uint8_t COMMAND_CHANNEL = 0x6F; // secondary address 15
    using IECDevice::listen;
    using IECDevice::unlisten;
    using IECDevice::canWrite;
    using IECDevice::write;
    std::string _received;
};

} // namespace

TEST_CASE("only the carriage return after a command is dropped")
{
    CommandRecorder drive;
    CHECK(drive.received("I0") == "I0");
    CHECK(drive.received("I0\r") == "I0");

    // A memory write of 4 bytes, the last of them 13, with and without the carriage return
    const std::string memory_write("M-W\x00\x03\x04\x01\x02\x03\r", 10);
    CHECK(drive.received(memory_write) == memory_write);
    CHECK(drive.received(memory_write + "\r") == memory_write);

    const std::string other_byte("M-W\x00\x03\x01\x05", 7);
    CHECK(drive.received(other_byte + "\r") == other_byte);

    // A memory read of 13 bytes, with and without the carriage return
    const std::string memory_read("M-R\x00\x03\r", 6);
    CHECK(drive.received(memory_read) == memory_read);
    CHECK(drive.received(memory_read + "\r") == memory_read);
}
