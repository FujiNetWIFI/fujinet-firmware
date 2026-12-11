#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "IWMDiskTestSupport.h"

TEST_CASE("every PO block reads back as stored, in any order")
{
    auto image = numbered_blocks(FLOPPY_BLOCKS);
    MemFile file(image);
    TestDisk disk;
    REQUIRE(disk.mount(&file, PO_TEST_FILE, image.size(), DISK_ACCESS_MODE_READ)
            .is_success());
    CHECK(disk.device_active);

    for (uint32_t block : {3, 0, 1, 279, 279, 2})
    {
        CAPTURE(block);
        CHECK(read_block(disk, block) == slice(image, block * BLOCK_SIZE, BLOCK_SIZE));
    }

    CHECK_FALSE(read_block(disk, FLOPPY_BLOCKS).has_value());
    CHECK(bus.outcome == Outcome::Error);
    CHECK(last_sp_error == SP_ERR::IOERROR);
    check_closed_once(disk, file);
}

TEST_CASE("a PO write lands in its block and reads back")
{
    auto image = numbered_blocks(FLOPPY_BLOCKS);
    MemFile file(image);
    TestDisk disk;
    REQUIRE(disk.mount(&file, PO_TEST_FILE, image.size(), DISK_ACCESS_MODE_WRITE)
            .is_success());

    std::vector<uint8_t> data = filled(BLOCK_SIZE, 0x77);
    data[300] = 0x22;
    CHECK(write_block(disk, 5, data) == Outcome::Success);

    std::vector<uint8_t> expected = image;
    std::copy(data.begin(), data.end(), expected.begin() + 5 * BLOCK_SIZE);
    CHECK(file.contents() == expected);
    CHECK(read_block(disk, 5) == data);
    check_closed_once(disk, file);
}

TEST_CASE("a read-only disk refuses writes as write-protected")
{
    auto image = numbered_blocks(FLOPPY_BLOCKS);
    MemFile file(image);
    TestDisk disk;
    REQUIRE(disk.mount(&file, PO_TEST_FILE, image.size(), DISK_ACCESS_MODE_READ)
            .is_success());

    CHECK(write_block(disk, 5, filled(BLOCK_SIZE, 0x77)) == Outcome::Error);
    CHECK(last_sp_error == SP_ERR::NOWRITE);
    CHECK(file.contents() == image);
    check_closed_once(disk, file);
}

TEST_CASE("DO blocks are read from their two interleaved sectors")
{
    auto image = numbered_blocks(FLOPPY_BLOCKS);
    MemFile file(image);
    TestDisk disk;
    REQUIRE(disk.mount(&file, DO_TEST_FILE, image.size(), DISK_ACCESS_MODE_READ)
            .is_success());

    for (uint32_t block : {0, 1, 2, 3, 4, 5, 6, 7, 8, 279})
    {
        CAPTURE(block);
        CHECK(read_block(disk, block) == do_block(image, block));
    }
    check_closed_once(disk, file);
}

TEST_CASE("a DO write lands in the block's two sectors and reads back")
{
    auto image = numbered_blocks(FLOPPY_BLOCKS);
    MemFile file(image);
    TestDisk disk;
    REQUIRE(disk.mount(&file, DO_TEST_FILE, image.size(), DISK_ACCESS_MODE_WRITE)
            .is_success());

    std::vector<uint8_t> data = filled(SECTOR_SIZE, 0x11);
    data.resize(BLOCK_SIZE, 0x22);
    CHECK(write_block(disk, 9, data) == Outcome::Success);

    // Block 9 is the second of track 1: sectors 13 and 12.
    std::vector<uint8_t> expected = image;
    std::fill_n(expected.begin() + TRACK_SIZE + 13 * SECTOR_SIZE, SECTOR_SIZE, 0x11);
    std::fill_n(expected.begin() + TRACK_SIZE + 12 * SECTOR_SIZE, SECTOR_SIZE, 0x22);
    CHECK(file.contents() == expected);
    CHECK(read_block(disk, 9) == data);
    check_closed_once(disk, file);
}

TEST_CASE("a .dsk is DOS order unless block 2 holds a ProDOS volume header")
{
    SUBCASE("DOS order")
    {
        auto image = numbered_blocks(FLOPPY_BLOCKS);
        MemFile file(image);
        TestDisk disk;
        CHECK(disk.mount(&file, DSK_TEST_FILE, image.size(), DISK_ACCESS_MODE_READ)
              .is_success());
        CHECK(read_block(disk, 3) == do_block(image, 3));
        check_closed_once(disk, file);
    }

    SUBCASE("ProDOS order")
    {
        auto image = numbered_blocks(FLOPPY_BLOCKS);
        uint8_t *header = image.data() + 2 * BLOCK_SIZE;
        header[0] = 0; // no previous directory block
        header[1] = 0;
        header[4] = 0xF0; // volume directory header
        u16le_t totalBlocks;
        totalBlocks = (uint16_t)FLOPPY_BLOCKS;
        memcpy(header + 0x29, &totalBlocks, sizeof(totalBlocks));
        MemFile file(image);
        TestDisk disk;
        CHECK(disk.mount(&file, DSK_TEST_FILE, image.size(), DISK_ACCESS_MODE_READ)
              .is_success());
        CHECK(read_block(disk, 3) == slice(image, 3 * BLOCK_SIZE, BLOCK_SIZE));
        check_closed_once(disk, file);
    }
}

TEST_CASE("2MG blocks start after the header, whatever the name says")
{
    for (const char *name : {TWO_MG_TEST_FILE, PO_TEST_FILE})
    {
        CAPTURE(name);
        auto image = two_mg_image(8);
        MemFile file(image);
        TestDisk disk;
        REQUIRE(disk.mount(&file, name, image.size(), DISK_ACCESS_MODE_WRITE)
                .is_success());

        CHECK(read_block(disk, 6)
              == slice(image, TWO_MG_HEADER_SIZE + 6 * BLOCK_SIZE, BLOCK_SIZE));
        CHECK(write_block(disk, 1, filled(BLOCK_SIZE, 0x77)) == Outcome::Success);
        CHECK(slice(file.contents(), TWO_MG_HEADER_SIZE + BLOCK_SIZE, BLOCK_SIZE)
              == filled(BLOCK_SIZE, 0x77));
        CHECK(slice(file.contents(), 0, TWO_MG_HEADER_SIZE)
              == slice(image, 0, TWO_MG_HEADER_SIZE));
        check_closed_once(disk, file);
    }
}

TEST_CASE("unmount closes the image once and the drive reports offline")
{
    auto image = numbered_blocks(FLOPPY_BLOCKS);
    MemFile file(image);
    TestDisk disk;
    REQUIRE(disk.mount(&file, PO_TEST_FILE, image.size(), DISK_ACCESS_MODE_WRITE)
            .is_success());

    check_closed_once(disk, file);
    CHECK_FALSE(disk.device_active);
    CHECK_FALSE(disk.isMounted());
    CHECK_FALSE(read_block(disk, 1).has_value());
    CHECK(last_sp_error == SP_ERR::OFFLINE);
    CHECK(write_block(disk, 1, filled(BLOCK_SIZE, 0x77)) == Outcome::Error);
    CHECK(last_sp_error == SP_ERR::OFFLINE);
    CHECK(file.closes == 1);
    CHECK_FALSE(file.usedAfterClose);
}

TEST_CASE("a DO the media refuses leaves no disk mounted")
{
    auto image = numbered_blocks(FLOPPY_BLOCKS - 1); // not a size MediaTypeDO accepts
    MemFile file(image);
    TestDisk disk;
    disk.mount(&file, DO_TEST_FILE, image.size(), DISK_ACCESS_MODE_READ);

    CHECK_FALSE(disk.isMounted());
    CHECK_FALSE(read_block(disk, 0).has_value());
}

TEST_CASE("a failed read/write mount leaves the next read-only disk write protected")
{
    auto bad_image = numbered_blocks(FLOPPY_BLOCKS - 1);
    auto image = numbered_blocks(FLOPPY_BLOCKS);
    MemFile bad(bad_image);
    MemFile file(image);
    TestDisk disk;

    REQUIRE(disk.mount(&bad, DO_TEST_FILE, bad_image.size(), DISK_ACCESS_MODE_WRITE)
            .is_error());
    REQUIRE(disk.mount(&file, PO_TEST_FILE, image.size(), DISK_ACCESS_MODE_READ)
            .is_success());

    CHECK((disk.create_status() & STATCODE_WRITE_PROTECT) != 0);
}

TEST_CASE("write protect follows the mounted disk")
{
    auto image = numbered_blocks(FLOPPY_BLOCKS);
    MemFile file(image);
    TestDisk disk;
    CHECK(disk.isReadOnly());

    REQUIRE(disk.mount(&file, PO_TEST_FILE, image.size(), DISK_ACCESS_MODE_WRITE)
            .is_success());
    CHECK_FALSE(disk.isReadOnly());
    CHECK((disk.create_status() & STATCODE_WRITE_PROTECT) == 0);

    disk.unmount();
    CHECK(disk.isReadOnly());
}

TEST_CASE("a read-only disk with high-score blocks reports writable")
{
    auto image = two_mg_image(8);
    // "HI", then the first and last high-score blocks, little-endian
    const uint8_t scores[] = {'H', 'I', 3, 0, 4, 0};
    memcpy(image.data() + 48, scores, sizeof(scores));
    MemFile file(image);
    TestDisk disk;
    REQUIRE(disk.mount(&file, TWO_MG_TEST_FILE, image.size(), DISK_ACCESS_MODE_READ)
            .is_success());

    CHECK_FALSE(disk.isReadOnly());
    CHECK((disk.create_status() & STATCODE_WRITE_PROTECT) == 0);
}

TEST_CASE("mounting over a disk closes the old image and reports the switch once")
{
    auto first_image = numbered_blocks(FLOPPY_BLOCKS);
    auto second_image = numbered_blocks(2 * FLOPPY_BLOCKS);
    MemFile first(first_image);
    MemFile second(second_image);
    TestDisk disk;

    REQUIRE(disk.mount(&first, PO_TEST_FILE, first_image.size(), DISK_ACCESS_MODE_READ)
            .is_success());
    REQUIRE(disk.mount(&second, PO_TEST_FILE, second_image.size(), DISK_ACCESS_MODE_READ)
            .is_success());
    CHECK(first.closes == 1);
    CHECK(second.closes == 0);

    SUBCASE("a block past 2 reports offline once, then reads")
    {
        CHECK_FALSE(read_block(disk, 300).has_value());
        CHECK(last_sp_error == SP_ERR::OFFLINE);
        CHECK(read_block(disk, 300) == slice(second_image, 300 * BLOCK_SIZE, BLOCK_SIZE));
    }

    SUBCASE("blocks 0 to 2 read straight away and clear the switch")
    {
        CHECK(read_block(disk, 2) == slice(second_image, 2 * BLOCK_SIZE, BLOCK_SIZE));
        CHECK(read_block(disk, 300) == slice(second_image, 300 * BLOCK_SIZE, BLOCK_SIZE));
    }

    check_closed_once(disk, second);
}

TEST_CASE("a new DOS 3.3 disk is a copy of blank.do")
{
    auto blank = numbered_blocks(FLOPPY_BLOCKS);
    FlashFiles flash(blank);
    std::vector<uint8_t> empty;
    MemFile file(empty);
    TestDisk disk;

    CHECK(disk.write_blank(&file, new_disk(NEW_DO, 0)).is_success());
    CHECK(file.contents() == blank);
}

TEST_CASE("a new ProDOS disk has its boot block, volume directory, and bitmap")
{
    constexpr uint32_t BLOCKS = 280;
    auto boot = filled(BLOCK_SIZE, 0xB0);
    FlashFiles flash(numbered_blocks(1), boot);

    for (uint8_t type : {NEW_PO, NEW_2MG})
    {
        CAPTURE(type);
        const size_t start = type == NEW_2MG ? TWO_MG_HEADER_SIZE : 0;
        std::vector<uint8_t> empty;
        MemFile file(empty);
        TestDisk disk;
        REQUIRE(disk.write_blank(&file, new_disk(type, BLOCKS)).is_success());

        const auto &image = file.contents();
        REQUIRE(image.size() == start + BLOCKS * BLOCK_SIZE);
        CHECK(slice(image, start, BLOCK_SIZE) == boot);

        const uint8_t *header = &image[start + 2 * BLOCK_SIZE + 4];
        CHECK((header[0] >> 4) == 0xF);
        u16le_t totalBlocks;
        memcpy(&totalBlocks, header + 37, sizeof(totalBlocks));
        CHECK(totalBlocks == BLOCKS);

        // Blocks 0 to 6 are taken: boot, directory, and the bitmap itself.
        const uint8_t *bitmap = &image[start + 6 * BLOCK_SIZE];
        CHECK(bitmap[0] == 0x01);
        CHECK(bitmap[1] == 0xFF);
        CHECK(bitmap[BLOCKS / 8 - 1] == 0xFF);
        CHECK(bitmap[BLOCKS / 8] == 0x00);
    }
}

TEST_CASE("a ProDOS disk under 140K, or over 65535 blocks, isn't created")
{
    for (uint32_t blocks : {0u, FLOPPY_BLOCKS - 1, 65536u})
    {
        CAPTURE(blocks);
        std::vector<uint8_t> empty;
        MemFile file(empty);
        TestDisk disk;

        CHECK(disk.write_blank(&file, new_disk(NEW_PO, blocks)).is_error());
        CHECK(file.contents().empty());
    }
}

TEST_CASE("a DO of the wrong size doesn't mount, and its image is left open")
{
    std::vector<uint8_t> image(512, 0);
    MemFile file(image);
    {
        TestDisk disk;
        CHECK(disk.mount(&file, "iwm_disk_test.do", image.size(), DISK_ACCESS_MODE_READ).is_error());
        CHECK_FALSE(disk.isMounted());
    }
    CHECK(file.closes == 0);
}
