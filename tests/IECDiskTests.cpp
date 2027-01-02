#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

#include "iec/drive.h"
#include "IECBusHandler.h"
#include "cbm_defines.h"
#include "../meatloaf/device/fnfile.h"
#include "../meatloaf/disk/d64.h"
#include "CBMBlankDisk.h"
#include "romMountStubs.h"
#include "meat_media.h"

namespace
{

#define D64_TEST_FILE "iec_disk_test.d64"

constexpr uint8_t DEVICE_NUMBER = 8;
constexpr uint8_t LOAD_CHANNEL = 0;
constexpr uint8_t SAVE_CHANNEL = 1;
constexpr size_t SECTOR_SIZE = 256;
constexpr size_t D64_SIZE = 174848;
constexpr uint8_t DIRECTORY_TRACK = 18;
constexpr uint8_t FILE_TRACK = 17;
constexpr uint8_t PRG_CLOSED = 0x82;
constexpr uint8_t SHIFTED_SPACE = 0xA0;

// Reaches the channel handlers the bus calls, which are the only way in to a
// file on the mounted image.
class TestDrive : public iecDrive
{
public:
    TestDrive() : iecDrive(DEVICE_NUMBER) {}
    using iecDrive::open;
    using iecDrive::read;
    using iecDrive::write;
    using iecDrive::close;
    using iecDrive::execute;
};

// Reaches the header and directory entry writes, which no drive command uses yet.
class TestD64Stream : public D64MStream
{
public:
    using D64MStream::D64MStream;
    using MMediaStream::readEntry;
    using MMediaStream::writeEntry;
    using MMediaStream::writeHeader;
};

class CloseRecorder : public TestDrive
{
public:
    std::vector<uint8_t> closed;

protected:
    void close(uint8_t channel) override
    {
        closed.push_back(channel);
        TestDrive::close(channel);
    }
};

// Follows whether the drive wants activity shown, as DisplayLEDs does.
class ActivityRecorder : public Display
{
public:
    bool active = false;

    void idle() override { active = false; }
    void activity() override { active = true; }
    void status(uint8_t code) override
    {
        if (code != ST_OK)
            active = false;
    }
};

// Byte offset of a track and sector: 21 sectors a track up to 17, 19 to 24,
// 18 to 30, and 17 after.
size_t d64_offset(uint8_t track, uint8_t sector)
{
    size_t block = 0;
    for (uint8_t prior = 1; prior < track; prior++)
        block += prior <= 17 ? 21 : prior <= 24 ? 19 : prior <= 30 ? 18 : 17;
    return (block + sector) * SECTOR_SIZE;
}

struct D64File
{
    const char *name;
    std::vector<uint8_t> contents;
};

// A formatted D64 holding PRG files, the first written from track 17 sector 0
// on, the next from track 16, and so on, in 254-byte pieces that each link to
// the next.
std::vector<uint8_t> d64_with_files(const std::vector<D64File> &files)
{
    MemFile blank(std::vector<uint8_t>{});
    REQUIRE(CBMBlankDisk::create(&blank, D64_TEST_FILE, SECTOR_SIZE, D64_SIZE / SECTOR_SIZE)
                .is_success());
    std::vector<uint8_t> image = blank.contents();
    REQUIRE(image.size() == D64_SIZE);

    for (size_t idx = 0; idx < files.size(); idx++)
    {
        const D64File &file = files[idx];
        uint8_t track = (uint8_t)(FILE_TRACK - idx);
        size_t pieces = (file.contents.size() + 253) / 254;
        for (size_t piece = 0; piece < pieces; piece++)
        {
            uint8_t *sector = image.data() + d64_offset(track, (uint8_t)piece);
            size_t start = piece * 254;
            size_t length = std::min<size_t>(254, file.contents.size() - start);
            bool last = piece + 1 == pieces;
            sector[0] = last ? 0 : track;
            sector[1] = last ? (uint8_t)(length + 1) : (uint8_t)(piece + 1);
            memcpy(sector + 2, file.contents.data() + start, length);
        }

        uint8_t *entry = image.data() + d64_offset(DIRECTORY_TRACK, 1) + idx * 32;
        entry[2] = PRG_CLOSED;
        entry[3] = track;
        entry[4] = 0;
        memset(entry + 5, SHIFTED_SPACE, 16);
        memcpy(entry + 5, file.name, strlen(file.name));
        entry[30] = (uint8_t)pieces;
        entry[31] = 0;
    }
    return image;
}

// Reads the open channel to its end, as a LOAD does.
std::vector<uint8_t> read_all(TestDrive &drive, uint8_t channel)
{
    std::vector<uint8_t> data;
    uint8_t buffer[64];
    bool eoi = false;
    while (!eoi)
    {
        uint8_t got = drive.read(channel, buffer, sizeof(buffer), &eoi);
        if (got == 0)
            break;
        data.insert(data.end(), buffer, buffer + got);
    }
    return data;
}

bool contains(const std::vector<uint8_t> &data, const std::string &text)
{
    return std::search(data.begin(), data.end(), text.begin(), text.end()) != data.end();
}

void check_closed_once(TestDrive &drive, const MemFile &file)
{
    drive.unmount();
    CHECK(file.closes == 1);
    CHECK_FALSE(file.usedAfterClose);
}

} // namespace

TEST_CASE("the free blocks of a D64 with 40 tracks include the last five")
{
    auto image = d64_with_files({{"HELLO", make_image(100)}});
    image.resize(196608);
    uint8_t *bam = image.data() + d64_offset(DIRECTORY_TRACK, 0);
    for (uint8_t used : {0, 10})
    {
        CAPTURE(used);
        // What the image has for tracks 36 to 40, behind the disk name
        for (uint8_t track = 0; track < 5; track++)
            bam[0xAC + track * 4] = 17 - used;

        MemFile file(image);
        TestDrive drive;
        REQUIRE(drive.mount(&file, D64_TEST_FILE, image.size(), DISK_ACCESS_MODE_READ)
                .is_success());
        REQUIRE(drive.open(LOAD_CHANNEL, "$"));
        auto listing = read_all(drive, LOAD_CHANNEL);
        drive.close(LOAD_CHANNEL);
        REQUIRE(listing.size() > 32);
        const uint8_t *footer = listing.data() + listing.size() - 32;
        CHECK(footer[2] + 256 * footer[3] == 664 + 5 * (17 - used));
        check_closed_once(drive, file);
    }
}

TEST_CASE("a DNP lists its files and free blocks")
{
    constexpr size_t TRACK_SIZE = 256 * SECTOR_SIZE;
    const auto hello = make_image(300);
    std::vector<uint8_t> image(3 * TRACK_SIZE);

    // Header at 1/1, which links to the directory at 1/34
    uint8_t *header = image.data() + SECTOR_SIZE;
    header[0] = 1;
    header[1] = 34;
    memset(header + 4, SHIFTED_SPACE, 23);
    memcpy(header + 4, "NATIVE", 6);

    // A bit for each sector from 1/2 offset 32 on, set if it is free: 35 sectors used on
    // track 1, two on track 2, none on track 3
    uint8_t *bam = image.data() + 2 * SECTOR_SIZE + 32;
    memset(bam, 0xFF, 3 * 32);
    memset(bam, 0, 4);
    bam[4] = 0x1F;
    bam[32] = 0x3F;

    uint8_t *entry = image.data() + 34 * SECTOR_SIZE;
    entry[1] = 0xFF;
    entry[2] = PRG_CLOSED;
    entry[3] = 2;
    entry[4] = 0;
    memset(entry + 5, SHIFTED_SPACE, 16);
    memcpy(entry + 5, "HELLO", 5);
    entry[30] = 2;

    uint8_t *data = image.data() + TRACK_SIZE;
    data[0] = 2;
    data[1] = 1;
    memcpy(data + 2, hello.data(), 254);
    data[SECTOR_SIZE + 1] = 300 - 254 + 1;
    memcpy(data + SECTOR_SIZE + 2, hello.data() + 254, 300 - 254);

    MemFile file(image);
    FnFileMFileSystem::attach("native", &file, "/disk.dnp", image.size());
    {
        TestDrive drive;
        REQUIRE(drive.open(LOAD_CHANNEL, "FNFILE://NATIVE/DISK.DNP"));
        auto listing = read_all(drive, LOAD_CHANNEL);
        drive.close(LOAD_CHANNEL);
        CHECK(contains(listing, "NATIVE"));
        CHECK(contains(listing, "\"HELLO\""));
        REQUIRE(listing.size() > 32);
        const uint8_t *footer = listing.data() + listing.size() - 32;
        CHECK(footer[2] + 256 * footer[3] == 3 * 256 - 35 - 2);

        REQUIRE(drive.open(LOAD_CHANNEL, "HELLO"));
        CHECK(read_all(drive, LOAD_CHANNEL) == hello);
        drive.close(LOAD_CHANNEL);
    }
    FnFileMFileSystem::detach("native");
}

TEST_CASE("each file on a mounted D64 reads back as stored")
{
    auto hello = make_image(600);
    auto world = make_image(100);
    auto image = d64_with_files({{"HELLO", hello}, {"WORLD", world}});
    MemFile file(image);
    TestDrive drive;
    REQUIRE(drive.mount(&file, D64_TEST_FILE, image.size(), DISK_ACCESS_MODE_READ)
            .is_success());

    for (int pass = 0; pass < 2; pass++)
    {
        CAPTURE(pass);
        REQUIRE(drive.open(LOAD_CHANNEL, "WORLD"));
        CHECK(drive.getStatusCode() == ST_OK);
        CHECK(read_all(drive, LOAD_CHANNEL) == world);
        drive.close(LOAD_CHANNEL);

        REQUIRE(drive.open(LOAD_CHANNEL, "HELLO"));
        CHECK(read_all(drive, LOAD_CHANNEL) == hello);
        drive.close(LOAD_CHANNEL);
    }
    check_closed_once(drive, file);
}

TEST_CASE("CLOSE sent with TALK closes the channel")
{
    constexpr uint8_t TALK_DRIVE = 0x40 | DEVICE_NUMBER;
    constexpr uint8_t UNTALK = 0x5F;
    constexpr uint8_t CLOSE_LOAD_CHANNEL = 0xE0 | LOAD_CHANNEL;

    CloseRecorder drive;
    IECBusHandler bus(0, 1, 2);
    bus.useNetIEC();
    bus.begin();
    REQUIRE(bus.attachDevice(&drive));

    REQUIRE(bus.atnCommand(TALK_DRIVE, CLOSE_LOAD_CHANNEL).is_success());
    SUBCASE("the task runs before UNTALK") { bus.task(); }
    SUBCASE("UNTALK comes before the task runs") {}
    REQUIRE(bus.atnCommand(UNTALK, 0).is_success());
    bus.task();
    CHECK(drive.closed == std::vector<uint8_t>{LOAD_CHANNEL});
}

TEST_CASE("the directory of an empty D64 lists its free blocks")
{
    auto image = d64_with_files({});
    MemFile file(image);
    TestDrive drive;
    REQUIRE(drive.mount(&file, D64_TEST_FILE, image.size(), DISK_ACCESS_MODE_READ)
            .is_success());

    REQUIRE(drive.open(LOAD_CHANNEL, "$"));
    CHECK(drive.getStatusCode() == ST_OK);
    auto listing = read_all(drive, LOAD_CHANNEL);
    drive.close(LOAD_CHANNEL);
    CHECK(contains(listing, "BLOCKS FREE."));
    REQUIRE(listing.size() >= 32);
    const uint8_t *footer = listing.data() + listing.size() - 32;
    CHECK(footer[2] + 256 * footer[3] == 664);
    check_closed_once(drive, file);
}

TEST_CASE("the directory lists each file on the D64")
{
    auto image = d64_with_files({{"HELLO", make_image(600)}, {"WORLD", make_image(100)}});
    MemFile file(image);
    TestDrive drive;
    REQUIRE(drive.mount(&file, D64_TEST_FILE, image.size(), DISK_ACCESS_MODE_READ)
            .is_success());

    REQUIRE(drive.open(LOAD_CHANNEL, "$"));
    auto listing = read_all(drive, LOAD_CHANNEL);
    drive.close(LOAD_CHANNEL);
    CHECK(contains(listing, "\"HELLO\""));
    CHECK(contains(listing, "\"WORLD\""));
    CHECK(contains(listing, "PRG"));
    check_closed_once(drive, file);
}

TEST_CASE("a D71 lists its files and reads them from both sides")
{
    constexpr size_t D71_SECTORS = 1366;
    constexpr size_t SIDE_SECTORS = 683;
    const char *name = "iec_disk_test.d71";
    MemFile blank(std::vector<uint8_t>{});
    REQUIRE(CBMBlankDisk::create(&blank, name, SECTOR_SIZE, D71_SECTORS).is_success());
    std::vector<uint8_t> image = blank.contents();

    // One sector on track 17 of the first side, one on the first track of the second
    struct { const char *name; uint8_t track; size_t offset; } files[] = {
        {"FRONT", 17, d64_offset(17, 0)},
        {"BACK", 36, SIDE_SECTORS * SECTOR_SIZE},
    };
    for (size_t idx = 0; idx < 2; idx++)
    {
        uint8_t *sector = image.data() + files[idx].offset;
        sector[0] = 0;
        sector[1] = 101; // the last byte used: 100 bytes of data
        memset(sector + 2, files[idx].track, 100);

        uint8_t *entry = image.data() + d64_offset(DIRECTORY_TRACK, 1) + idx * 32;
        entry[2] = PRG_CLOSED;
        entry[3] = files[idx].track;
        memset(entry + 5, SHIFTED_SPACE, 16);
        memcpy(entry + 5, files[idx].name, strlen(files[idx].name));
        entry[30] = 1;
    }

    MemFile file(image);
    TestDrive drive;
    REQUIRE(drive.mount(&file, name, image.size(), DISK_ACCESS_MODE_READ).is_success());

    CHECK(drive.open(LOAD_CHANNEL, "$"));
    auto listing = read_all(drive, LOAD_CHANNEL);
    drive.close(LOAD_CHANNEL);
    CHECK(contains(listing, "\"FRONT\""));
    CHECK(contains(listing, "\"BACK\""));
    REQUIRE(listing.size() >= 32);
    const uint8_t *footer = listing.data() + listing.size() - 32;
    CHECK(footer[2] + 256 * footer[3] == 1328); // blocks free

    for (const auto &entry : files)
    {
        CHECK(drive.open(LOAD_CHANNEL, entry.name));
        CHECK(read_all(drive, LOAD_CHANNEL) == std::vector<uint8_t>(100, entry.track));
        drive.close(LOAD_CHANNEL);
    }
    check_closed_once(drive, file);
}

TEST_CASE("the display shows activity while a directory is open")
{
    auto image = d64_with_files({{"HELLO", make_image(600)}});
    MemFile file(image);
    ActivityRecorder display;
    TestDrive drive;
    drive.setDisplay(&display);
    REQUIRE(drive.mount(&file, D64_TEST_FILE, image.size(), DISK_ACCESS_MODE_READ)
            .is_success());

    REQUIRE(drive.open(LOAD_CHANNEL, "$"));
    CHECK(display.active);
    read_all(drive, LOAD_CHANNEL);
    CHECK(display.active);
    drive.close(LOAD_CHANNEL);
    CHECK_FALSE(display.active);

    CHECK_FALSE(drive.open(LOAD_CHANNEL, "MISSING"));
    CHECK_FALSE(display.active);
    check_closed_once(drive, file);
}

TEST_CASE("a file not on the D64 isn't found")
{
    auto image = d64_with_files({{"HELLO", make_image(600)}});
    MemFile file(image);
    TestDrive drive;
    REQUIRE(drive.mount(&file, D64_TEST_FILE, image.size(), DISK_ACCESS_MODE_READ)
            .is_success());

    CHECK_FALSE(drive.open(LOAD_CHANNEL, "MISSING"));
    CHECK(drive.getStatusCode() == ST_FILE_NOT_FOUND);
    check_closed_once(drive, file);
}

TEST_CASE("the directory still lists after a file wasn't found")
{
    auto hello = make_image(600);
    auto image = d64_with_files({{"HELLO", hello}});
    MemFile file(image);
    TestDrive drive;
    REQUIRE(drive.mount(&file, D64_TEST_FILE, image.size(), DISK_ACCESS_MODE_READ)
            .is_success());

    CHECK_FALSE(drive.open(LOAD_CHANNEL, "MISSING"));
    CHECK(drive.getStatusCode() == ST_FILE_NOT_FOUND);

    CHECK(drive.open(LOAD_CHANNEL, "$"));
    CHECK(contains(read_all(drive, LOAD_CHANNEL), "\"HELLO\""));
    drive.close(LOAD_CHANNEL);
    CHECK(drive.open(LOAD_CHANNEL, "HELLO"));
    CHECK(read_all(drive, LOAD_CHANNEL) == hello);
    drive.close(LOAD_CHANNEL);
    check_closed_once(drive, file);
}

TEST_CASE("a wildcard name opens the first matching file on the D64")
{
    auto hello = make_image(600);
    auto image = d64_with_files({{"HELLO", hello}, {"WORLD", make_image(100)}});
    MemFile file(image);
    TestDrive drive;
    REQUIRE(drive.mount(&file, D64_TEST_FILE, image.size(), DISK_ACCESS_MODE_READ)
            .is_success());

    REQUIRE(drive.open(LOAD_CHANNEL, "HEL*"));
    CHECK(drive.getStatusCode() == ST_OK);
    CHECK(read_all(drive, LOAD_CHANNEL) == hello);
    drive.close(LOAD_CHANNEL);
    check_closed_once(drive, file);
}

TEST_CASE("a D81 counts the free blocks on both halves of the disk")
{
    constexpr size_t D81_SECTORS = 3200;
    constexpr size_t DIRECTORY_SECTOR = 39 * 40 + 3;
    const char *name = "iec_disk_test.d81";
    MemFile blank(std::vector<uint8_t>{});
    REQUIRE(CBMBlankDisk::create(&blank, name, SECTOR_SIZE, D81_SECTORS).is_success());
    std::vector<uint8_t> image = blank.contents();

    uint8_t *entry = image.data() + DIRECTORY_SECTOR * SECTOR_SIZE;
    entry[2] = PRG_CLOSED;
    entry[3] = 1;
    memset(entry + 5, SHIFTED_SPACE, 16);
    memcpy(entry + 5, "HELLO", 5);
    entry[30] = 1;

    MemFile file(image);
    TestDrive drive;
    REQUIRE(drive.mount(&file, name, image.size(), DISK_ACCESS_MODE_READ).is_success());

    REQUIRE(drive.open(LOAD_CHANNEL, "$"));
    auto listing = read_all(drive, LOAD_CHANNEL);
    drive.close(LOAD_CHANNEL);
    REQUIRE(listing.size() >= 32);
    const uint8_t *footer = listing.data() + listing.size() - 32;
    CHECK(footer[2] + 256 * footer[3] == 3160); // blocks free
    check_closed_once(drive, file);
}

TEST_CASE("saving to a file on a D64 is refused as write-protected")
{
    auto image = d64_with_files({{"HELLO", make_image(600)}});
    MemFile file(image);
    TestDrive drive;
    REQUIRE(drive.mount(&file, D64_TEST_FILE, image.size(), DISK_ACCESS_MODE_WRITE)
            .is_success());

    CHECK_FALSE(drive.open(SAVE_CHANNEL, "NEWFILE"));
    CHECK(drive.getStatusCode() == ST_WRITE_PROTECT_ON);
    CHECK_FALSE(drive.open(SAVE_CHANNEL, "@:HELLO"));
    CHECK(drive.getStatusCode() == ST_WRITE_PROTECT_ON);
    CHECK(file.contents() == image);
    check_closed_once(drive, file);
}

TEST_CASE("writing the header of a D64 changes its disk name and nothing else")
{
    const std::string name = "NEW NAME        ";
    auto image = d64_with_files({{"HELLO", make_image(600)}});
    MemFile file(image);
    auto container = std::make_shared<FnFileMStream>("header");
    FnFileMFileSystem::attach("header", &file, "/disk.d64", image.size());
    REQUIRE(container->open(std::ios_base::in | std::ios_base::out));
    {
        TestD64Stream disk(container);
        memcpy(&disk.header, image.data() + d64_offset(DIRECTORY_TRACK, 0) + 0x90,
               sizeof(disk.header));
        memcpy(disk.header.disk_name, name.data(), name.size());
        CHECK(disk.writeHeader());
        CHECK(std::string(disk.header.disk_name, name.size()) == name);
    }
    FnFileMFileSystem::detach("header");

    memcpy(image.data() + d64_offset(DIRECTORY_TRACK, 0) + 0x90, name.data(), name.size());
    CHECK(file.contents() == image);
}

TEST_CASE("writing a directory entry of a D64 changes that entry and nothing else")
{
    std::vector<D64File> files;
    for (const char *name : {"ONE", "TWO", "THREE", "FOUR", "FIVE", "SIX", "SEVEN", "EIGHT"})
        files.push_back({name, make_image(100)});
    auto image = d64_with_files(files);

    // A second directory sector at 18/4, with a ninth file
    uint8_t *directory = image.data() + d64_offset(DIRECTORY_TRACK, 1);
    uint8_t *second = image.data() + d64_offset(DIRECTORY_TRACK, 4);
    memcpy(second, directory, 32);
    second[0] = 0;
    second[1] = 0xFF;
    memcpy(second + 5, "NINE", 4);
    directory[0] = DIRECTORY_TRACK;
    directory[1] = 4;

    for (uint16_t index : {1, 2, 8, 9, 0, 17})
    {
        CAPTURE(index);
        const bool exists = index >= 1 && index <= 9;
        MemFile file(image);
        auto container = std::make_shared<FnFileMStream>("entry");
        FnFileMFileSystem::attach("entry", &file, "/disk.d64", image.size());
        REQUIRE(container->open(std::ios_base::in | std::ios_base::out));
        {
            TestD64Stream disk(container);
            REQUIRE(disk.readEntry(exists ? index : 1));
            memcpy(disk.entry.filename, "RENAMED", 7);
            CHECK(disk.writeEntry(index) == exists);
        }
        FnFileMFileSystem::detach("entry");

        auto expected = image;
        if (exists)
            memcpy(expected.data() + d64_offset(DIRECTORY_TRACK, index == 9 ? 4 : 1) +
                   (index - 1) % 8 * 32 + 5, "RENAMED", 7);
        CHECK(file.contents() == expected);
    }
}

TEST_CASE("a drive command with missing or bad arguments answers with an error")
{
    auto hello = make_image(600);
    auto image = d64_with_files({{"HELLO", hello}});
    MemFile file(image);
    TestDrive drive;
    REQUIRE(drive.mount(&file, D64_TEST_FILE, image.size(), DISK_ACCESS_MODE_READ)
            .is_success());

    for (const std::string command : {"", "U", "U1", "U1 2 0", "B-P", "B-P 2", "M-R", "M-W",
                                      "M-E", "M-R\x01", "M-W\x01", "M-E\x01"})
    {
        CAPTURE(command);
        drive.execute(command.data(), (uint8_t)command.size());
        CHECK(drive.getStatusCode() == ST_SYNTAX_INVALID);
    }

    // No file on the channel, no such channel, and a directory instead of a file
    REQUIRE(drive.open(3, "$"));
    for (const std::string command : {"U1 2 0 18 1", "U1 200 0 18 1", "U1 3 0 18 1",
                                      "B-P 2 0", "B-P 200 0", "B-P 3 0"})
    {
        CAPTURE(command);
        drive.execute(command.data(), (uint8_t)command.size());
        CHECK(drive.getStatusCode() == ST_NO_CHANNEL);
    }
    drive.close(3);

    // A count of 200 with two bytes to write
    const char short_write[] = {'M', '-', 'W', 0, 4, (char)200, 1, 2};
    drive.execute(short_write, sizeof(short_write));
    CHECK(drive.getStatusCode() == ST_OK);

    REQUIRE(drive.open(LOAD_CHANNEL, "HELLO"));
    CHECK(read_all(drive, LOAD_CHANNEL) == hello);
    drive.close(LOAD_CHANNEL);
    check_closed_once(drive, file);
}

TEST_CASE("mounting over a disk closes the old image once")
{
    auto first_image = d64_with_files({{"FIRST", make_image(300)}});
    auto second_contents = make_image(400);
    auto second_image = d64_with_files({{"SECOND", second_contents}});
    MemFile first(first_image);
    MemFile second(second_image);
    TestDrive drive;

    REQUIRE(drive.mount(&first, D64_TEST_FILE, first_image.size(), DISK_ACCESS_MODE_READ)
            .is_success());
    REQUIRE(drive.mount(&second, D64_TEST_FILE, second_image.size(), DISK_ACCESS_MODE_READ)
            .is_success());
    CHECK(first.closes == 1);
    CHECK(second.closes == 0);

    REQUIRE(drive.open(LOAD_CHANNEL, "SECOND"));
    CHECK(read_all(drive, LOAD_CHANNEL) == second_contents);
    drive.close(LOAD_CHANNEL);
    CHECK_FALSE(drive.open(LOAD_CHANNEL, "FIRST"));
    check_closed_once(drive, second);
}

TEST_CASE("a damaged file on a D64 doesn't hang the drive")
{
    auto hello = make_image(600);
    auto image = d64_with_files({{"LOOP", make_image(600)}, {"CUT", make_image(600)},
                                 {"HELLO", hello}});
    // LOOP's second block links back to its first
    image[d64_offset(FILE_TRACK, 1) + 1] = 0;
    // CUT's last block is the last on the disk, and the image ends 100 bytes into it
    const size_t cut_block = d64_offset(35, 16);
    image[d64_offset(FILE_TRACK - 1, 1)] = 35;
    image[d64_offset(FILE_TRACK - 1, 1) + 1] = 16;
    image[cut_block] = 0;
    image[cut_block + 1] = 255;
    image.resize(cut_block + 100);
    MemFile file(image);
    TestDrive drive;
    REQUIRE(drive.mount(&file, D64_TEST_FILE, image.size(), DISK_ACCESS_MODE_READ)
            .is_success());

    CHECK_FALSE(drive.open(LOAD_CHANNEL, "LOOP"));
    CHECK(drive.getStatusCode() == ST_FILE_NOT_FOUND);

    CHECK(drive.open(LOAD_CHANNEL, "CUT"));
    CHECK(read_all(drive, LOAD_CHANNEL).size() == 2 * 254 + 98);
    drive.close(LOAD_CHANNEL);

    REQUIRE(drive.open(LOAD_CHANNEL, "HELLO"));
    CHECK(read_all(drive, LOAD_CHANNEL) == hello);
    drive.close(LOAD_CHANNEL);
    check_closed_once(drive, file);
}

namespace
{

// A network stream that has an empty read each time it reconnects
class ReconnectingStream : public MStream
{
public:
    explicit ReconnectingStream(uint32_t size) { _size = size; }
    bool isOpen() override { return true; }
    bool open(std::ios_base::openmode) override { return true; }
    void close() override {}
    bool seek(uint32_t pos) override { _position = pos; return true; }
    uint32_t write(const uint8_t *, uint32_t) override { return 0; }
    uint32_t read(uint8_t *buf, uint32_t size) override
    {
        _reconnect = !_reconnect;
        if (_reconnect)
            return 0;
        size = std::min<uint32_t>({size, 100, available()});
        memset(buf, 0, size);
        _position += size;
        return size;
    }

private:
    bool _reconnect = false;
};

class NetworkImage : public MMediaStream
{
public:
    explicit NetworkImage(uint32_t size) : MMediaStream(std::make_shared<ReconnectingStream>(size))
    {
        _size = size;
    }
    bool readHeader() override { return true; }
    uint32_t readFile(uint8_t *, uint32_t) override { return 0; }
    uint32_t writeFile(uint8_t *, uint32_t) override { return 0; }
};

} // namespace

TEST_CASE("a file on a network image loads in full when the connection drops")
{
    constexpr uint32_t FILE_SIZE = 600;
    TestDrive drive;
    iecChannelHandlerFile handler(&drive, new NetworkImage(FILE_SIZE));
    uint8_t value;
    uint32_t length = 0;
    while (handler.read(&value, 1) == 1)
        length++;
    CHECK(length == FILE_SIZE);
}

TEST_CASE("unmount closes the image once and its files are gone")
{
    auto image = d64_with_files({{"HELLO", make_image(600)}});
    MemFile file(image);
    TestDrive drive;
    REQUIRE(drive.mount(&file, D64_TEST_FILE, image.size(), DISK_ACCESS_MODE_READ)
            .is_success());

    check_closed_once(drive, file);
    CHECK_FALSE(drive.open(LOAD_CHANNEL, "HELLO"));
    CHECK(drive.getStatusCode() == ST_FILE_NOT_FOUND);
    CHECK(file.closes == 1);
    CHECK_FALSE(file.usedAfterClose);
}

TEST_CASE("U1 reads the block it is given and B-P moves within it")
{
    constexpr uint8_t BLOCK_CHANNEL = 2;
    auto image = d64_with_files({{"HELLO", make_image(600)}});
    // Tell the blocks apart, and give one of them different bytes throughout
    for (uint8_t sector = 0; sector < 4; sector++)
        memset(image.data() + d64_offset(5, sector), 0x50 + sector, SECTOR_SIZE);
    const std::vector<uint8_t> numbered = make_image(SECTOR_SIZE);
    memcpy(image.data() + d64_offset(35, 16), numbered.data(), SECTOR_SIZE);

    MemFile file(image);
    TestDrive drive;
    REQUIRE(drive.mount(&file, D64_TEST_FILE, image.size(), DISK_ACCESS_MODE_READ)
            .is_success());
    REQUIRE(drive.open(BLOCK_CHANNEL, "#"));

    auto execute = [&](const std::string &command) {
        drive.execute(command.data(), (uint8_t)command.size());
        return drive.getStatusCode();
    };

    // The spellings BASIC programs use
    const char *commands[] = {"U1 2 0 5 0", "U1:2,0,5,1", "U1: 2  0  5  2 ", "U1:2 0 5 3"};
    for (uint8_t sector = 0; sector < 4; sector++)
    {
        CAPTURE(commands[sector]);
        CHECK(execute(commands[sector]) == ST_OK);
        CHECK(read_all(drive, BLOCK_CHANNEL)
              == std::vector<uint8_t>(SECTOR_SIZE, 0x50 + sector));
    }

    // One byte of a block, then another block, then a place in that one
    uint8_t byte = 0;
    bool eoi = false;
    CHECK(execute("U1 2 0 5 1") == ST_OK);
    CHECK(drive.read(BLOCK_CHANNEL, &byte, 1, &eoi) == 1);
    CHECK(byte == 0x51);
    CHECK(execute("U1 2 0 35 16") == ST_OK);
    CHECK(read_all(drive, BLOCK_CHANNEL) == numbered);
    CHECK(execute("B-P 2 200") == ST_OK);
    CHECK(read_all(drive, BLOCK_CHANNEL)
          == std::vector<uint8_t>(numbered.begin() + 200, numbered.end()));

    // Track 35 has sectors 0 to 16
    CHECK(execute("U1 2 0 35 17") == ST_ILLEGAL_TS_COMMAND);
    CHECK(execute("U1 2 0 36 0") == ST_ILLEGAL_TS_COMMAND);

    drive.close(BLOCK_CHANNEL);
    check_closed_once(drive, file);
}

TEST_CASE("an image with an unknown extension doesn't mount, and its image is left open")
{
    std::vector<uint8_t> image(512, 0);
    MemFile file(image);
    {
        TestDrive drive;
        CHECK(drive.mount(&file, "iec_disk_test.xyz", image.size(), DISK_ACCESS_MODE_READ).is_error());
        CHECK_FALSE(drive.isMounted());
    }
    CHECK(file.closes == 0);
}

TEST_CASE("a directory entry's type goes by its extension")
{
    CHECK(iecDrive::entryType("game.prg") == MEDIATYPE_PRG);
    CHECK(iecDrive::entryType("GAME.D64") == MEDIATYPE_D64);
    CHECK(iecDrive::entryType("/disks/v1.0.d71") == MEDIATYPE_D71);
    CHECK(iecDrive::entryType("game.D81") == MEDIATYPE_D81);
    CHECK(iecDrive::entryType("game.t64") == MEDIATYPE_UNKNOWN);
    CHECK(iecDrive::entryType("d64") == MEDIATYPE_UNKNOWN);
}

TEST_CASE("programs in T64 and TCRT tape images load from their load address")
{
    const auto program = make_image(600);
    std::vector<uint8_t> expected = {0x01, 0x08};
    expected.insert(expected.end(), program.begin(), program.end());

    auto put = [](std::vector<uint8_t> &image, size_t offset, const std::vector<uint8_t> &bytes) {
        std::copy(bytes.begin(), bytes.end(), image.begin() + offset);
    };

    // T64: a 32-byte entry from $40 on, its name padded with spaces
    std::vector<uint8_t> t64(0x400 + program.size());
    put(t64, 0x40, {0x01, 0x82, 0x01, 0x08, 0x59, 0x0A, 0, 0, 0x00, 0x04, 0, 0});
    memcpy(t64.data() + 0x50, "SPACE INVADERS  ", 16);
    put(t64, 0x60, {0x01, 0x82, 0x01, 0x08, 0x59, 0x0A, 0, 0, 0x00, 0x04, 0, 0});
    memcpy(t64.data() + 0x70, "SIXTEEN LETTERS!", 16);
    put(t64, 0x400, program);
    t64.resize(t64.size() + 300, 0xEA); // more data after the program

    // TCRT: a 32-byte entry from $E7 on, its name padded with zeros, and data from $D8 on
    std::vector<uint8_t> tcrt(0x10D8 + program.size());
    memcpy(tcrt.data() + 0xE7, "SPACE INVADERS", 14);
    put(tcrt, 0xF7, {0x01, 0x10, 0x00, 0x58, 0x02, 0x00, 0x01, 0x08});
    tcrt[0x107 + 16] = 0xFF;
    put(tcrt, 0x10D8, program);
    tcrt.resize(tcrt.size() + 300, 0xEA); // more data after the program

    struct Tape
    {
        const char *path;
        const char *load_name; // unshifted letters, as a computer sends them
        const std::vector<uint8_t> &image;
    };
    for (const Tape &tape : {Tape{"/games.t64", "FNFILE://TAPE/GAMES.T64", t64},
                             Tape{"/games.tcrt", "FNFILE://TAPE/GAMES.TCRT", tcrt}})
    {
        CAPTURE(tape.path);
        MemFile file(tape.image);
        FnFileMFileSystem::attach("tape", &file, tape.path, tape.image.size());
        {
            TestDrive drive;
            REQUIRE(drive.open(LOAD_CHANNEL, tape.load_name));
            auto listing = read_all(drive, LOAD_CHANNEL);
            drive.close(LOAD_CHANNEL);
            CHECK(contains(listing, "\"SPACE INVADERS\""));
            CHECK(contains(listing, "\"SIXTEEN LETTERS!\"") == (&tape.image == &t64));

            CHECK(drive.open(LOAD_CHANNEL, "SPACE INVADERS"));
            CHECK(read_all(drive, LOAD_CHANNEL) == expected);
            drive.close(LOAD_CHANNEL);
        }
        FnFileMFileSystem::detach("tape");
    }
}
