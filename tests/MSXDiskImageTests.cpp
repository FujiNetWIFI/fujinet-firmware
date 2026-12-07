#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

#include "MSXDiskImage.h"
#include "RawDisk.h"
#include "fsFlash.h"
#include "fujiHost.h"

// media.cpp's sibling-file helpers go through the host; these tests never reach them.
const char *fujiHost::get_prefix() { return ""; }
bool fujiHost::file_exists(const char *) { return false; }
fnFile *fujiHost::fnfile_open(const char *, char *, int, const char *) { return nullptr; }
file_size_t fujiHost::file_size(fnFile *) { return file_size_t(-1); }

namespace
{

#define MSX_DISK_TEST_FILE "msxdisk_test.tmp"

constexpr uint16_t DATE = (30 << 9) | (6 << 5) | 15; // 2010-06-15
constexpr uint16_t TIME = (13 << 11) | (45 << 5) | 21; // 13:45:42
constexpr uint32_t SERIAL = 0x12345678;

uint16_t le16(const std::vector<uint8_t> &image, size_t offset)
{
    return image[offset] | (image[offset + 1] << 8);
}

uint32_t le32(const std::vector<uint8_t> &image, size_t offset)
{
    return le16(image, offset) | (static_cast<uint32_t>(le16(image, offset + 2)) << 16);
}

// The template CONFIG ships has its own BPB; make it differ from what create writes.
struct BootTemplate
{
    uint8_t sector[512];
    BootTemplate()
    {
        memset(sector, 0xAA, sizeof(sector));
        sector[0] = 0xEB;
        sector[1] = 0x3C;
        sector[2] = 0x90;
        memcpy(sector + 3, "NEXTOR3 ", 8);
        memcpy(sector + 0x20, "VOL_ID", 6);
        sector[0x26] = 0;
    }
};

std::vector<uint8_t> pattern(size_t length, uint8_t seed)
{
    std::vector<uint8_t> data(length);
    for (size_t idx = 0; idx < length; idx++)
        data[idx] = static_cast<uint8_t>(seed + idx * 3 + 1);
    return data;
}

// Writes the /msx/ templates into data/msx/ under the working directory, which fsFlash reads
// on the host, and removes them again.
struct Templates
{
    std::map<std::string, std::vector<uint8_t>> files;

    Templates()
    {
        BootTemplate boot;
        set("bootsect.bin", std::vector<uint8_t>(boot.sector, boot.sector + sizeof(boot.sector)));
        set("msxdos/MSXDOS.SYS", pattern(2432, 1));
        set("msxdos/COMMAND.COM", pattern(6400, 9));
        set("nextor/NEXTOR.SYS", pattern(4533, 17));
        set("nextor/COMMAND3.COM", pattern(28477, 25));
        fsFlash.start();
    }

    ~Templates()
    {
        std::error_code ignored;
        std::filesystem::remove_all("data/msx", ignored);
        std::filesystem::remove("data", ignored);
    }

    void set(const std::string &path, const std::vector<uint8_t> &data)
    {
        std::filesystem::path full = std::filesystem::path("data/msx") / path;
        std::filesystem::create_directories(full.parent_path());
        FILE *file = std::fopen(full.string().c_str(), "wb");
        REQUIRE(file != nullptr);
        if (!data.empty())
            REQUIRE(std::fwrite(data.data(), 1, data.size(), file) == data.size());
        std::fclose(file);
        files[path] = data;
    }

    void remove(const std::string &path)
    {
        std::filesystem::remove(std::filesystem::path("data/msx") / path);
        files.erase(path);
    }

    void set_boot(const BootTemplate &boot)
    {
        set("bootsect.bin", std::vector<uint8_t>(boot.sector, boot.sector + sizeof(boot.sector)));
    }
};

// Makes an image into the test file; the file is left for the caller.
success_is_true make_image(uint32_t blocks, MSXDiskImage::DOS dos)
{
    FILE *file = std::fopen(MSX_DISK_TEST_FILE, "wb");
    REQUIRE(file != nullptr);
    auto result = MSXDiskImage::create(file, blocks, dos, fsFlash, SERIAL, DATE, TIME);
    std::fclose(file);
    return result;
}

std::vector<uint8_t> read_image()
{
    FILE *file = std::fopen(MSX_DISK_TEST_FILE, "rb");
    REQUIRE(file != nullptr);
    std::fseek(file, 0, SEEK_END);
    std::vector<uint8_t> contents(std::ftell(file));
    std::fseek(file, 0, SEEK_SET);
    REQUIRE(std::fread(contents.data(), 1, contents.size(), file) == contents.size());
    std::fclose(file);
    return contents;
}

uint16_t fat_entry(const std::vector<uint8_t> &image, size_t fatOffset, uint16_t cluster)
{
    size_t offset = fatOffset + cluster * 3 / 2;
    uint16_t pair = le16(image, offset);
    return cluster % 2 == 0 ? pair & 0xFFF : pair >> 4;
}

struct Layout
{
    uint32_t blocks;
    uint8_t media;
    uint16_t heads;
    uint16_t sectorsPerFAT;
    size_t dataStart;
};

constexpr Layout LAYOUTS[] = {{720, 0xF8, 1, 2, 12}, {1440, 0xF9, 2, 3, 14}};

} // namespace

using DOS = MSXDiskImage::DOS;

TEST_CASE("the image is exactly the requested size")
{
    Templates templates;
    for (const Layout &layout : LAYOUTS)
    {
        REQUIRE(make_image(layout.blocks, DOS::MSXDOS1).is_success());
        CHECK(read_image().size() == layout.blocks * 512u);
    }
    std::remove(MSX_DISK_TEST_FILE);
}

TEST_CASE("the boot sector carries the geometry and the serial")
{
    Templates templates;
    BootTemplate boot;
    for (const Layout &layout : LAYOUTS)
    {
        REQUIRE(make_image(layout.blocks, DOS::MSXDOS1).is_success());
        auto image = read_image();

        CHECK(memcmp(image.data(), boot.sector, 0x0B) == 0);
        CHECK(le16(image, 0x0B) == 512);
        CHECK(image[0x0D] == 2);
        CHECK(le16(image, 0x0E) == 1);
        CHECK(image[0x10] == 2);
        CHECK(le16(image, 0x11) == 112);
        CHECK(le16(image, 0x13) == layout.blocks);
        CHECK(image[0x15] == layout.media);
        CHECK(le16(image, 0x16) == layout.sectorsPerFAT);
        CHECK(le16(image, 0x18) == 9);
        CHECK(le16(image, 0x1A) == layout.heads);
        CHECK(le16(image, 0x1C) == 0);
        CHECK(le32(image, 0x27) == SERIAL);
        CHECK(memcmp(image.data() + 0x1E, boot.sector + 0x1E, 0x27 - 0x1E) == 0);
        CHECK(memcmp(image.data() + 0x2B, boot.sector + 0x2B, 512 - 0x2B) == 0);
    }
    std::remove(MSX_DISK_TEST_FILE);
}

TEST_CASE("both FATs hold the media byte and the chains of each file")
{
    Templates templates;
    for (const Layout &layout : LAYOUTS)
    {
        REQUIRE(make_image(layout.blocks, DOS::MSXDOS1).is_success());
        auto image = read_image();

        size_t fat1 = 512;
        size_t fat2 = fat1 + layout.sectorsPerFAT * 512;
        CHECK(memcmp(image.data() + fat1, image.data() + fat2, layout.sectorsPerFAT * 512) == 0);
        CHECK(image[fat1] == layout.media);
        CHECK(image[fat1 + 1] == 0xFF);
        CHECK(image[fat1 + 2] == 0xFF);

        // 2432 bytes take 3 clusters (2-4); 6400 take 7 (5-11).
        CHECK(fat_entry(image, fat1, 2) == 3);
        CHECK(fat_entry(image, fat1, 3) == 4);
        CHECK(fat_entry(image, fat1, 4) == 0xFFF);
        for (uint16_t cluster = 5; cluster < 11; cluster++)
            CHECK(fat_entry(image, fat1, cluster) == cluster + 1);
        CHECK(fat_entry(image, fat1, 11) == 0xFFF);
        CHECK(fat_entry(image, fat1, 12) == 0);
        CHECK(fat_entry(image, fat1, 13) == 0);
    }
    std::remove(MSX_DISK_TEST_FILE);
}

TEST_CASE("the root directory lists each file")
{
    Templates templates;
    for (const Layout &layout : LAYOUTS)
    {
        REQUIRE(make_image(layout.blocks, DOS::MSXDOS1).is_success());
        auto image = read_image();

        size_t root = (1 + 2 * layout.sectorsPerFAT) * 512;
        CHECK(memcmp(image.data() + root, "MSXDOS  SYS", 11) == 0);
        CHECK(image[root + 11] == 0x20);
        CHECK(le16(image, root + 0x16) == TIME);
        CHECK(le16(image, root + 0x18) == DATE);
        CHECK(le16(image, root + 0x1A) == 2);
        CHECK(le32(image, root + 0x1C) == 2432);

        CHECK(memcmp(image.data() + root + 32, "COMMAND COM", 11) == 0);
        CHECK(image[root + 32 + 11] == 0x20);
        CHECK(le16(image, root + 32 + 0x16) == TIME);
        CHECK(le16(image, root + 32 + 0x18) == DATE);
        CHECK(le16(image, root + 32 + 0x1A) == 5);
        CHECK(le32(image, root + 32 + 0x1C) == 6400);

        for (size_t idx = root + 64; idx < root + 7 * 512; idx++)
            REQUIRE(image[idx] == 0);
    }
    std::remove(MSX_DISK_TEST_FILE);
}

TEST_CASE("file bytes sit at their clusters, padded with zeros")
{
    Templates templates;
    for (const Layout &layout : LAYOUTS)
    {
        REQUIRE(make_image(layout.blocks, DOS::MSXDOS1).is_success());
        auto image = read_image();

        size_t first = layout.dataStart * 512;
        size_t second = first + 3 * 1024;
        CHECK(memcmp(image.data() + first, templates.files["msxdos/MSXDOS.SYS"].data(), 2432) == 0);
        for (size_t idx = first + 2432; idx < second; idx++)
            REQUIRE(image[idx] == 0);
        CHECK(memcmp(image.data() + second, templates.files["msxdos/COMMAND.COM"].data(), 6400)
              == 0);
        size_t end = second + 7 * 1024;
        for (size_t idx = second + 6400; idx < image.size(); idx++)
            REQUIRE(image[idx] == 0);
        CHECK(end <= image.size());
    }
    std::remove(MSX_DISK_TEST_FILE);
}

TEST_CASE("a Nextor disk lists Nextor's files and then the MSX-DOS 1 ones")
{
    Templates templates;
    REQUIRE(make_image(720, DOS::NEXTOR).is_success());
    auto image = read_image();

    struct Expected
    {
        const char *name;
        const char *path;
        uint16_t cluster;
        uint32_t size;
    };
    // 4533, 28477, 2432 and 6400 bytes take 5, 28, 3 and 7 clusters.
    const Expected expected[] = {{"NEXTOR  SYS", "nextor/NEXTOR.SYS", 2, 4533},
                                 {"COMMAND3COM", "nextor/COMMAND3.COM", 7, 28477},
                                 {"MSXDOS  SYS", "msxdos/MSXDOS.SYS", 35, 2432},
                                 {"COMMAND COM", "msxdos/COMMAND.COM", 38, 6400}};
    size_t root = 5 * 512;
    size_t data = 12 * 512;
    for (size_t idx = 0; idx < 4; idx++)
    {
        size_t entry = root + idx * 32;
        CHECK(memcmp(image.data() + entry, expected[idx].name, 11) == 0);
        CHECK(le16(image, entry + 0x1A) == expected[idx].cluster);
        CHECK(le32(image, entry + 0x1C) == expected[idx].size);
        CHECK(memcmp(image.data() + data + (expected[idx].cluster - 2) * 1024,
                     templates.files[expected[idx].path].data(), expected[idx].size)
              == 0);
    }
    for (size_t idx = root + 4 * 32; idx < root + 7 * 512; idx++)
        REQUIRE(image[idx] == 0);
    std::remove(MSX_DISK_TEST_FILE);
}

TEST_CASE("an image with no DOS is formatted and empty")
{
    Templates templates;
    REQUIRE(make_image(720, DOS::NONE).is_success());
    auto image = read_image();
    CHECK(image[512] == 0xF8);
    CHECK(fat_entry(image, 512, 2) == 0);
    for (size_t idx = 5 * 512; idx < image.size(); idx++)
        REQUIRE(image[idx] == 0);
    std::remove(MSX_DISK_TEST_FILE);
}

TEST_CASE("an unknown DOS is refused")
{
    Templates templates;
    CHECK(make_image(720, static_cast<DOS>(3)).is_error());
    std::remove(MSX_DISK_TEST_FILE);
}

TEST_CASE("a zero-length file takes no clusters")
{
    Templates templates;
    templates.set("msxdos/MSXDOS.SYS", {});
    REQUIRE(make_image(720, DOS::MSXDOS1).is_success());
    auto image = read_image();

    size_t root = 5 * 512;
    CHECK(le16(image, root + 0x1A) == 0);
    CHECK(le32(image, root + 0x1C) == 0);
    CHECK(le16(image, root + 32 + 0x1A) == 2);
    CHECK(fat_entry(image, 512, 2) == 3);
    CHECK(fat_entry(image, 512, 3) == 4);
    std::remove(MSX_DISK_TEST_FILE);
}

TEST_CASE("files that end on a sector or cluster boundary copy intact")
{
    Templates templates;
    for (size_t size : {512u, 1024u, 1536u, 2048u})
    {
        templates.set("msxdos/MSXDOS.SYS", pattern(size, 3));
        REQUIRE(make_image(720, DOS::MSXDOS1).is_success());
        auto image = read_image();

        size_t clusters = (size + 1023) / 1024;
        size_t first = 12 * 512;
        CHECK(le32(image, 5 * 512 + 0x1C) == size);
        CHECK(memcmp(image.data() + first, templates.files["msxdos/MSXDOS.SYS"].data(), size)
              == 0);
        for (size_t idx = first + size; idx < first + clusters * 1024; idx++)
            REQUIRE(image[idx] == 0);
        CHECK(le16(image, 5 * 512 + 32 + 0x1A) == 2 + clusters);
        CHECK(memcmp(image.data() + first + clusters * 1024,
                     templates.files["msxdos/COMMAND.COM"].data(), 6400)
              == 0);
    }
    std::remove(MSX_DISK_TEST_FILE);
}

TEST_CASE("a bad block count writes nothing")
{
    Templates templates;
    for (uint32_t blocks : {0u, 719u, 1000u, 2880u})
    {
        REQUIRE(make_image(blocks, DOS::NONE).is_error());
        CHECK(read_image().empty());
    }
    std::remove(MSX_DISK_TEST_FILE);
}

TEST_CASE("a boot sector that isn't a Nextor one is refused")
{
    Templates templates;
    BootTemplate boot;
    boot.sector[0] = 0x00;
    templates.set_boot(boot);
    CHECK(make_image(720, DOS::NONE).is_error());

    BootTemplate noVolumeId;
    noVolumeId.sector[0x22] = 'X';
    templates.set_boot(noVolumeId);
    CHECK(make_image(720, DOS::NONE).is_error());

    BootTemplate nearJump;
    nearJump.sector[0] = 0xE9;
    templates.set_boot(nearJump);
    CHECK(make_image(720, DOS::NONE).is_success());
    std::remove(MSX_DISK_TEST_FILE);
}

TEST_CASE("a boot sector that isn't 512 bytes is refused")
{
    Templates templates;
    BootTemplate boot;
    std::vector<uint8_t> longer(boot.sector, boot.sector + sizeof(boot.sector));
    longer.push_back(0);
    templates.set("bootsect.bin", longer);
    CHECK(make_image(720, DOS::NONE).is_error());

    longer.resize(511);
    templates.set("bootsect.bin", longer);
    CHECK(make_image(720, DOS::NONE).is_error());
    std::remove(MSX_DISK_TEST_FILE);
}

TEST_CASE("a missing template is refused")
{
    Templates templates;
    templates.remove("msxdos/COMMAND.COM");
    CHECK(make_image(720, DOS::MSXDOS1).is_error());
    CHECK(make_image(720, DOS::NEXTOR).is_error());
    CHECK(make_image(720, DOS::NONE).is_success());

    templates.remove("bootsect.bin");
    CHECK(make_image(720, DOS::NONE).is_error());
    std::remove(MSX_DISK_TEST_FILE);
}

TEST_CASE("files that don't fit are refused")
{
    Templates templates;
    // 360K has 354 data clusters of 1024 bytes.
    templates.set("msxdos/MSXDOS.SYS", pattern(354 * 1024 + 1, 1));
    templates.set("msxdos/COMMAND.COM", {});
    CHECK(make_image(720, DOS::MSXDOS1).is_error());

    templates.set("msxdos/MSXDOS.SYS", pattern(354 * 1024, 1));
    CHECK(make_image(720, DOS::MSXDOS1).is_success());

    templates.set("msxdos/MSXDOS.SYS", pattern(200 * 1024, 1));
    templates.set("msxdos/COMMAND.COM", pattern(155 * 1024, 2));
    CHECK(make_image(720, DOS::MSXDOS1).is_error());

    templates.set("msxdos/COMMAND.COM", pattern(154 * 1024, 2));
    CHECK(make_image(720, DOS::MSXDOS1).is_success());
    std::remove(MSX_DISK_TEST_FILE);
}

TEST_CASE("a raw disk finds the floppy geometry in the new boot sector")
{
    Templates templates;
    struct Expected
    {
        uint32_t blocks;
        uint8_t sides;
    };
    for (Expected expected : {Expected{720, 1}, Expected{1440, 2}})
    {
        REQUIRE(make_image(expected.blocks, DOS::MSXDOS1).is_success());
        FILE *file = std::fopen(MSX_DISK_TEST_FILE, "r+b");
        REQUIRE(file != nullptr);
        auto disk = Media::open<RawDisk>(MSX_DISK_TEST_FILE, file, nullptr, false);
        REQUIRE(disk != nullptr);
        CHECK(disk->blockCount() == expected.blocks);
        CHECK(disk->cylinderCount() == 80);
        CHECK(disk->sideCount() == expected.sides);
        CHECK(disk->trackGeometry(0, 0).sectorCount == 9);
        disk->close();
    }
    std::remove(MSX_DISK_TEST_FILE);
}
