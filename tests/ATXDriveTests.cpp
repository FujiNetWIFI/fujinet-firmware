#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "SIODiskTestSupport.h"

#include <cstdint>
#include <algorithm>
#include <vector>

#include "fnSystem.h"
#include "atxImage.h"

using namespace atxImage;

namespace
{

// The drive's only clock. Each reading moves it on a microsecond, so the drive's
// busy-waits for the head see the disk turn; a delay moves it on by that much.
uint64_t testClock = 1000000;
// A read that runs the clock past this has hung waiting for the head.
uint64_t clockLimit = UINT64_MAX;

} // namespace

SystemManager fnSystem;
SystemManager::SystemManager() {}
uint64_t SystemManager::micros()
{
    if (++testClock > clockLimit)
    {
        clockLimit = UINT64_MAX;
        FAIL("the drive kept waiting for the head");
    }
    return testClock;
}
void SystemManager::delay_microseconds(uint32_t delay) { testClock += delay; }

namespace
{

#define ATX_TEST_FILE "atx_drive_test.atx"

constexpr uint64_t US_PER_UNIT = 8;
constexpr uint64_t UNITS_PER_ROTATION = 26042;
constexpr uint64_t US_PER_ROTATION = US_PER_UNIT * UNITS_PER_ROTATION;

// An ATX in a drive, and the moment its disk started turning. The tests see only
// what the drive answers to SIO commands.
class Drive
{
public:
    explicit Drive(const std::vector<uint8_t> &contents) : _file(contents), _start(testClock)
    {
        REQUIRE(_disk.mount(&_file, ATX_TEST_FILE, contents.size(), DISK_ACCESS_MODE_READ)
                .is_success());
        REQUIRE(_disk.mediatype() == MEDIATYPE_ATX);
    }

    // Turns the disk on until the head is over position, never backwards.
    void headAt(uint16_t position)
    {
        uint64_t rotations = (testClock - _start) / US_PER_ROTATION + 1;
        testClock = _start + US_PER_ROTATION * rotations + US_PER_UNIT * position;
    }

    uint16_t headPosition() const
    {
        return (testClock - _start) / US_PER_UNIT % UNITS_PER_ROTATION;
    }

    error_is_true read(uint16_t sector, uint16_t &readcount)
    {
        clockLimit = testClock + 10 * US_PER_ROTATION;
        Outcome outcome = send_command(_disk, CMD::DISK_READ, sector);
        clockLimit = UINT64_MAX;
        _answer = bus.answer;
        readcount = static_cast<uint16_t>(_answer.size());
        RETURN_ERROR_IF(outcome != Outcome::Data);
    }

    // What the last read sent the computer, whether or not it failed.
    std::vector<uint8_t> buffer(size_t size) const
    {
        REQUIRE(_answer.size() >= size);
        return {_answer.begin(), _answer.begin() + size};
    }

    Outcome write(uint16_t sector, const std::vector<uint8_t> &data)
    {
        return write_sector(_disk, sector, data);
    }

    std::vector<uint8_t> status()
    {
        REQUIRE(send_command(_disk, CMD::DISK_STATUS) == Outcome::Data);
        REQUIRE(bus.answer.size() == 4);
        return bus.answer;
    }

    uint8_t controllerStatus() { return static_cast<uint8_t>(~status()[1]); }

private:
    MemFile _file;
    TestDisk _disk;
    std::vector<uint8_t> _answer;
    uint64_t _start;
};

} // namespace

TEST_CASE("a mounted ATX reports its density and has its sector count")
{
    struct Expected
    {
        uint8_t density;
        uint16_t sectorCount;
        uint16_t sectorSize;
        uint8_t driveStatus;
        uint8_t formatTimeout;
    };
    for (Expected expected : {
             Expected{DENSITY_SINGLE, 720, 128, DISK_DRIVE_STATUS_MOTOR_RUNNING, 0xE0},
             Expected{DENSITY_MEDIUM, 1040, 128, DISK_DRIVE_STATUS_ENHANCED_DENSITY, 0xE0},
             Expected{DENSITY_DOUBLE, 720, 256, DISK_DRIVE_STATUS_DOUBLE_DENSITY, 0xFE},
         })
    {
        CAPTURE(expected.density);
        Drive drive(image(expected.density, {}));
        std::vector<uint8_t> status = drive.status();
        CHECK(status[0] == expected.driveStatus);
        CHECK(status[1] == 0xFF);
        CHECK(status[2] == expected.formatTimeout);

        // The image holds no tracks, but the drive still looks for its last sector.
        uint16_t readcount = 0;
        CHECK(drive.read(expected.sectorCount, readcount).is_error());
        CHECK(readcount == expected.sectorSize);
        CHECK(bus.outcome == Outcome::DataWithError);
        CHECK(drive.read(expected.sectorCount + 1, readcount).is_error());
        CHECK(bus.outcome == Outcome::Error);
    }
}

TEST_CASE("a sector reads back its data, a whole sector at a time")
{
    std::vector<uint8_t> track0 = track(0, plainSectors(18, 256));
    std::vector<uint8_t> track1 = track(1, plainSectors(18, 256));
    Drive drive(image(DENSITY_DOUBLE, {track0, track1}));

    uint16_t readcount = 0;
    REQUIRE(drive.read(1, readcount).is_success());
    CHECK(readcount == 128);
    CHECK(drive.buffer(128) == sectorBytes(1, 128));
    CHECK(drive.controllerStatus() == DISK_CTRL_STATUS_CLEAR);

    REQUIRE(drive.read(4, readcount).is_success());
    CHECK(readcount == 256);
    CHECK(drive.buffer(256) == sectorBytes(4, 256));

    REQUIRE(drive.read(18 + 2, readcount).is_success());
    CHECK(drive.buffer(256) == sectorBytes(2, 256));

    CHECK(drive.read(721, readcount).is_error());
    CHECK(readcount == 0);
}

TEST_CASE("an enhanced-density ATX reads its last sector")
{
    std::vector<std::vector<uint8_t>> tracks;
    for (uint8_t number = 0; number < 40; number++)
        tracks.push_back(track(number, plainSectors(26, 128)));
    Drive drive(image(DENSITY_MEDIUM, tracks));

    uint16_t readcount = 0;
    REQUIRE(drive.read(1040, readcount).is_success());
    CHECK(readcount == 128);
    CHECK(drive.buffer(128) == sectorBytes(26, 128));
}

TEST_CASE("of two copies of a sector, the drive reads the next to pass under the head")
{
    std::vector<Sector> sectors = {
        {1, 0, 5000, sectorBytes(10, 128)},
        {1, 0, 15000, sectorBytes(20, 128)},
    };
    Drive drive(image(DENSITY_SINGLE, {track(0, sectors)}));
    uint16_t readcount = 0;

    drive.headAt(1000);
    REQUIRE(drive.read(1, readcount).is_success());
    CHECK(drive.buffer(128) == sectorBytes(10, 128));

    drive.headAt(8000);
    REQUIRE(drive.read(1, readcount).is_success());
    CHECK(drive.buffer(128) == sectorBytes(20, 128));

    drive.headAt(20000);
    REQUIRE(drive.read(1, readcount).is_success());
    CHECK(drive.buffer(128) == sectorBytes(10, 128));
}

TEST_CASE("a read ends once the sector has passed under the head")
{
    std::vector<Sector> sectors = {{1, 0, 10000, sectorBytes(1, 128)}};
    Drive drive(image(DENSITY_SINGLE, {track(0, sectors)}));

    // A sector takes 1/18 of a turn to pass, then the CRC takes 2 ms.
    uint16_t passed = 10000 + UNITS_PER_ROTATION / 18;
    uint16_t readcount = 0;
    drive.headAt(1000);
    REQUIRE(drive.read(1, readcount).is_success());
    CHECK(drive.headPosition() >= passed);
    CHECK(drive.headPosition() < passed + 2000 / US_PER_UNIT + 50);
}

TEST_CASE("the drive waits for the exact position the image gives a sector")
{
    std::vector<Sector> sectors;
    for (uint8_t number = 1; number <= 8; number++)
        sectors.push_back({number, 0, static_cast<uint16_t>(5000 + number),
                           sectorBytes(number, 128)});
    Drive drive(image(DENSITY_SINGLE, {track(0, sectors)}));

    // Every read should end the same distance past the start of its sector.
    uint16_t readcount = 0;
    REQUIRE(drive.read(1, readcount).is_success());
    int distance = drive.headPosition() - sectors[0].position;
    for (const Sector &sector : sectors)
    {
        CAPTURE(sector.position);
        REQUIRE(drive.read(sector.number, readcount).is_success());
        CHECK(drive.headPosition() - sector.position == distance);
    }
}

TEST_CASE("the head takes time to reach another track, and a 1050's takes longer")
{
    struct Expected
    {
        uint8_t density;
        uint16_t sectorsPerTrack;
        uint64_t stepTime;
        uint64_t settleTime;
    };
    for (Expected expected : {
             Expected{DENSITY_SINGLE, 18, 5300, 0},
             Expected{DENSITY_MEDIUM, 26, 12410, 40000},
         })
    {
        CAPTURE(expected.density);
        // Without any sectors to wait for, only the head's movement changes how long a
        // read takes.
        Drive drive(image(expected.density, {}));
        auto timeRead = [&](uint16_t trackNumber) {
            uint16_t readcount = 0;
            uint64_t before = testClock;
            CHECK(drive.read(trackNumber * expected.sectorsPerTrack + 1, readcount)
                      .is_error());
            return testClock - before;
        };

        uint64_t withoutSeek = timeRead(0);
        CHECK(timeRead(1) - withoutSeek == expected.stepTime + expected.settleTime);
        CHECK(timeRead(1) == withoutSeek);
        CHECK(timeRead(39) - withoutSeek == 38 * expected.stepTime + expected.settleTime);
        CHECK(timeRead(29) - withoutSeek == 10 * expected.stepTime + expected.settleTime);
    }
}

TEST_CASE("a sector's recorded errors come back in the controller status")
{
    struct Expected
    {
        uint8_t density;
        uint8_t sectorStatus;
        uint8_t controllerStatus;
    };
    for (Expected expected : {
             Expected{DENSITY_SINGLE, STATUS_CRC_ERROR, DISK_CTRL_STATUS_CRC_ERROR},
             Expected{DENSITY_SINGLE, STATUS_DELETED, DISK_CTRL_STATUS_SECTOR_DELETED},
             Expected{DENSITY_SINGLE, STATUS_MISSING_DATA, DISK_CTRL_STATUS_SECTOR_MISSING},
             // A damaged address mark: the drive never finds the sector's data.
             Expected{DENSITY_SINGLE, STATUS_CRC_ERROR | STATUS_MISSING_DATA,
                      DISK_CTRL_STATUS_CRC_ERROR | DISK_CTRL_STATUS_SECTOR_MISSING},
             // Only an 810 raises data pending on a long sector.
             Expected{DENSITY_SINGLE, STATUS_LOST_DATA,
                      DISK_CTRL_STATUS_DATA_LOST | DISK_CTRL_STATUS_DATA_PENDING},
             Expected{DENSITY_MEDIUM, STATUS_LOST_DATA, DISK_CTRL_STATUS_DATA_LOST},
         })
    {
        CAPTURE(expected.density);
        CAPTURE(expected.sectorStatus);
        std::vector<Sector> sectors = plainSectors(2, 128);
        sectors[1].status = expected.sectorStatus;
        if (expected.sectorStatus & STATUS_MISSING_DATA)
            sectors[1].data.clear();
        Drive drive(image(expected.density, {track(0, sectors)}));

        uint16_t readcount = 0;
        CHECK(drive.read(2, readcount).is_error());
        CHECK(readcount == 128);
        CHECK(drive.controllerStatus() == expected.controllerStatus);
    }
}

TEST_CASE("a sector without data leaves the last sector's bytes in the buffer")
{
    std::vector<Sector> sectors = plainSectors(2, 128);
    sectors[1].status = STATUS_MISSING_DATA;
    sectors[1].data.clear();
    Drive drive(image(DENSITY_SINGLE, {track(0, sectors)}));

    uint16_t readcount = 0;
    REQUIRE(drive.read(1, readcount).is_success());
    CHECK(drive.read(2, readcount).is_error());
    CHECK(drive.buffer(128) == sectorBytes(1, 128));
}

TEST_CASE("a refused write leaves its data in the buffer for a failed read to send")
{
    std::vector<Sector> sectors = plainSectors(2, 128);
    sectors[1].status = STATUS_MISSING_DATA;
    sectors[1].data.clear();
    Drive drive(image(DENSITY_SINGLE, {track(0, sectors)}));

    uint16_t readcount = 0;
    REQUIRE(drive.read(1, readcount).is_success());
    CHECK(drive.write(1, filled(128, 0x77)) == Outcome::Error);
    CHECK(drive.read(2, readcount).is_error());
    CHECK(drive.buffer(128) == filled(128, 0x77));

    REQUIRE(drive.read(1, readcount).is_success());
    CHECK(drive.buffer(128) == sectorBytes(1, 128));
}

TEST_CASE("a sector the track doesn't have reads as missing")
{
    Drive drive(image(DENSITY_SINGLE, {track(0, plainSectors(2, 128))}));

    uint16_t readcount = 0;
    CHECK(drive.read(5, readcount).is_error());
    CHECK(drive.controllerStatus() == DISK_CTRL_STATUS_SECTOR_MISSING);
    CHECK(drive.read(18 + 1, readcount).is_error());
    CHECK(drive.controllerStatus() == DISK_CTRL_STATUS_SECTOR_MISSING);
}

TEST_CASE("an 810 retries a bad sector for three more turns of the disk; a 1050 doesn't")
{
    std::vector<Sector> sectors = plainSectors(2, 128);
    sectors[1].status = STATUS_CRC_ERROR;
    uint16_t readcount = 0;

    Drive drive810(image(DENSITY_SINGLE, {track(0, sectors)}));
    uint64_t before = testClock;
    CHECK(drive810.read(2, readcount).is_error());
    CHECK(testClock - before >= 3 * US_PER_ROTATION);
    CHECK(testClock - before < 5 * US_PER_ROTATION);

    Drive drive1050(image(DENSITY_MEDIUM, {track(0, sectors)}));
    before = testClock;
    CHECK(drive1050.read(2, readcount).is_error());
    CHECK(testClock - before < 2 * US_PER_ROTATION);

    // A good sector is read once.
    before = testClock;
    CHECK(drive810.read(1, readcount).is_success());
    CHECK(testClock - before < 2 * US_PER_ROTATION);
}

TEST_CASE("an 810 retries a bad sector that ends as the head reaches position 0")
{
    std::vector<Sector> sectors = plainSectors(2, 128);
    sectors[1].status = STATUS_CRC_ERROR;
    sectors[1].position = UNITS_PER_ROTATION - UNITS_PER_ROTATION / 18;
    Drive drive(image(DENSITY_SINGLE, {track(0, sectors)}));

    uint16_t readcount = 0;
    uint64_t before = testClock;
    CHECK(drive.read(2, readcount).is_error());
    CHECK(drive.controllerStatus() == DISK_CTRL_STATUS_CRC_ERROR);
    CHECK(testClock - before >= 3 * US_PER_ROTATION);
    CHECK(testClock - before < 5 * US_PER_ROTATION);
}

TEST_CASE("a weak sector reads back its bytes up to the weak offset, then a repeated value")
{
    std::vector<Sector> sectors = plainSectors(1, 128);
    sectors[0].weakOffset = 64;
    Drive drive(image(DENSITY_SINGLE, {track(0, sectors)}));

    uint16_t readcount = 0;
    REQUIRE(drive.read(1, readcount).is_success());
    std::vector<uint8_t> data = drive.buffer(128);
    std::vector<uint8_t> stored = sectorBytes(1, 128);
    CHECK(std::equal(data.begin(), data.begin() + 64, stored.begin()));
    for (size_t idx = 68; idx < 128; idx++)
    {
        CAPTURE(idx);
        CHECK(data[idx] == data[idx - 4]);
    }
    CHECK_FALSE(std::equal(data.begin() + 64, data.end(), stored.begin() + 64));
}

TEST_CASE("a track whose data comes before its sector list reads the same")
{
    Drive drive(image(DENSITY_SINGLE, {track(0, plainSectors(18, 128), true)}));

    uint16_t readcount = 0;
    REQUIRE(drive.read(18, readcount).is_success());
    CHECK(drive.buffer(128) == sectorBytes(18, 128));
}

TEST_CASE("a sector whose data isn't all in the image reads as missing")
{
    // The data offset is the second half of a sector's header.
    constexpr size_t FIRST_SECTOR_START = HEADER_SIZE + RECORD_HEADER_SIZE + TRACK_HEADER_SIZE
        + CHUNK_HEADER_SIZE + SECTOR_HEADER_SIZE / 2;
    constexpr size_t DATA_START = RECORD_HEADER_SIZE + TRACK_HEADER_SIZE
        + CHUNK_HEADER_SIZE + 2 * SECTOR_HEADER_SIZE + CHUNK_HEADER_SIZE;
    constexpr size_t DATA_SIZE = 2 * 128;
    for (uint32_t start : {DATA_START + DATA_SIZE - 127, DATA_START + DATA_SIZE,
                           size_t{0x10000}, size_t{0xFFFFFFFF}})
    {
        CAPTURE(start);
        std::vector<uint8_t> contents = image(DENSITY_SINGLE,
                                              {track(0, plainSectors(2, 128))});
        u32le_t field;
        field = start;
        memcpy(&contents[FIRST_SECTOR_START], field.bytes, sizeof(field.bytes));
        Drive drive(contents);

        uint16_t readcount = 0;
        REQUIRE(drive.read(2, readcount).is_success());
        CHECK(drive.read(1, readcount).is_error());
        CHECK(drive.controllerStatus() == DISK_CTRL_STATUS_SECTOR_MISSING);
        CHECK(drive.buffer(128) == sectorBytes(2, 128));
    }
}

TEST_CASE("a record shorter than its own header ends the image, keeping the tracks before it")
{
    constexpr uint16_t HOST_RECORD = 0x0100;
    for (uint32_t length : {0, 7})
    {
        CAPTURE(length);
        std::vector<uint8_t> record;
        put32(record, length);
        put16(record, HOST_RECORD);
        put16(record, 0);
        Drive drive(image(DENSITY_SINGLE, {track(0, plainSectors(18, 128)), record,
                                           track(1, plainSectors(18, 128))}));

        uint16_t readcount = 0;
        CHECK(drive.read(1, readcount).is_success());
        CHECK(drive.read(18 + 1, readcount).is_error());
    }
}

TEST_CASE("a weak chunk before the sector list still makes its sector weak")
{
    std::vector<Sector> sectors = plainSectors(1, 128);
    std::vector<uint8_t> record = track(0, sectors, true);
    std::vector<uint8_t> weak;
    putChunk(weak, CHUNK_HEADER_SIZE, 0x10, 0, 64);
    record.insert(record.begin() + RECORD_HEADER_SIZE + TRACK_HEADER_SIZE + CHUNK_HEADER_SIZE
                  + sectors[0].data.size(), weak.begin(), weak.end());
    Drive drive(image(DENSITY_SINGLE, {record}));

    uint16_t readcount = 0;
    REQUIRE(drive.read(1, readcount).is_success());
    std::vector<uint8_t> data = drive.buffer(128);
    CHECK(std::equal(data.begin(), data.begin() + 64, sectors[0].data.begin()));
    CHECK_FALSE(std::equal(data.begin() + 64, data.end(), sectors[0].data.begin() + 64));
}
