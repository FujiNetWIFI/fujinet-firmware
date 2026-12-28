#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

#include "iec/drive.h"
#include "cbm_defines.h"
#include "../meatloaf/device/fnfile.h"
#include "BlankImage.h"
#include "romMountStubs.h"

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
    REQUIRE(BlankImage::create(&blank, D64_TEST_FILE, SECTOR_SIZE, D64_SIZE / SECTOR_SIZE)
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
