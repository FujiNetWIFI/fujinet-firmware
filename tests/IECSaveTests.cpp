#include <doctest/doctest.h>

#include <algorithm>
#include <fstream>

#include "iec/drive.h"
#include "cbm_defines.h"

namespace
{

// A file on a disk with room for only so many bytes. A write that doesn't fit
// comes up short, or with write_back only shows when the file is closed.
class FullDiskStream : public MStream
{
public:
    FullDiskStream(size_t room, bool write_back) : _room(room), _write_back(write_back)
    {
        mode = std::ios_base::out;
    }
    bool isOpen() override { return true; }
    bool open(std::ios_base::openmode) override { return true; }
    void close() override { _error = _write_back && _written > _room; }
    bool seek(uint32_t) override { return false; }
    uint32_t read(uint8_t *, uint32_t) override { return 0; }
    uint32_t write(const uint8_t *, uint32_t length) override
    {
        if (!_write_back)
            length = std::min<size_t>(length, _room - _written);
        _written += length;
        return length;
    }

private:
    size_t _room;
    bool _write_back;
    size_t _written = 0;
};

class SaveDrive : public iecDrive
{
public:
    SaveDrive() : iecDrive(8) {}
    using iecDrive::open;
    using iecDrive::write;
    using iecDrive::close;
};

} // namespace

TEST_CASE("a save whose last bytes don't fit on the disk ends in a write error")
{
    constexpr size_t FILE_SIZE = 600;
    SaveDrive drive;
    for (bool write_back : {false, true})
    {
        for (size_t room : {FILE_SIZE, FILE_SIZE - 1})
        {
            CAPTURE(write_back);
            CAPTURE(room);
            drive.setStatusCode(ST_OK);
            {
                iecChannelHandlerFile handler(&drive, new FullDiskStream(room, write_back));
                uint8_t value = 0;
                for (size_t idx = 0; idx < FILE_SIZE; idx++)
                    REQUIRE(handler.write(&value, 1) == 1);
                CHECK(drive.getStatusCode() == ST_OK);
            }
            CHECK(drive.getStatusCode() == (room < FILE_SIZE ? ST_WRITE_VERIFY : ST_OK));
        }
    }
}

TEST_CASE("a save to a full local disk ends in a write error")
{
    SaveDrive drive;
    if (!std::ifstream("/dev/full")) // Linux only: no write to it ever fits
        return;

    constexpr uint8_t CHANNEL = 1;
    uint8_t contents[10] = {};
    REQUIRE(drive.open(CHANNEL, "@0:DEV/FULL"));
    CHECK(drive.write(CHANNEL, contents, sizeof(contents), true) == sizeof(contents));
    drive.close(CHANNEL);
    CHECK(drive.getStatusCode() == ST_WRITE_VERIFY);
}
