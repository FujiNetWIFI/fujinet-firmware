#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "DrivewireDiskTestSupport.h"

TEST_CASE("a .dsk mounts as DSK, writable or read-only")
{
    for (auto mode : {DISK_ACCESS_MODE_READ, DISK_ACCESS_MODE_WRITE})
    {
        MemFile file(numbered_sectors(4));
        drivewireDisk disk;
        CHECK(disk.mount(&file, DSK_TEST_FILE, file.contents().size(), mode).is_success());
        CHECK(disk.device_active);
        CHECK(disk.get_media_status() == drivewireDisk::DISK_STATUS_OK);
        check_closed_once(disk, file);
    }
}

TEST_CASE("every DSK sector reads back as stored, in any order")
{
    auto image = numbered_sectors(4);
    MemFile file(image);
    drivewireDisk disk;
    REQUIRE(disk.mount(&file, DSK_TEST_FILE, image.size(), DISK_ACCESS_MODE_READ)
           .is_success());

    for (uint32_t lsn : {2, 0, 1, 3, 3, 1})
    {
        CAPTURE(lsn);
        CHECK(read_block(disk, lsn) == sector_of(image, lsn));
    }
    check_closed_once(disk, file);
}

TEST_CASE("a DSK read at the block count reports EOF")
{
    MemFile file(numbered_sectors(4));
    drivewireDisk disk;
    REQUIRE(disk.mount(&file, DSK_TEST_FILE, file.contents().size(), DISK_ACCESS_MODE_READ)
           .is_success());

    CHECK(read_block(disk, 3).has_value());
    CHECK_FALSE(read_block(disk, 4).has_value());
    CHECK(disk.get_media_status() == EOF_STATUS);
    check_closed_once(disk, file);
}

TEST_CASE("a DSK write lands in its sector and reads back")
{
    auto image = numbered_sectors(4);
    MemFile file(image);
    drivewireDisk disk;
    REQUIRE(disk.mount(&file, DSK_TEST_FILE, image.size(), DISK_ACCESS_MODE_WRITE)
           .is_success());

    REQUIRE(read_block(disk, 2) == sector_of(image, 2));
    CHECK(write_filled(disk, 2, 0x77).is_success());
    CHECK(file.unflushed == 0);

    std::vector<uint8_t> expected = image;
    std::fill_n(expected.begin() + 2 * DRIVEWIRE_SECTOR_SIZE, DRIVEWIRE_SECTOR_SIZE, 0x77);
    CHECK(file.contents() == expected);
    CHECK(read_block(disk, 2) == sector_of(expected, 2));
    check_closed_once(disk, file);
}

TEST_CASE("a DSK write past the end, or to a read-only mount, is refused")
{
    for (auto mode : {DISK_ACCESS_MODE_READ, DISK_ACCESS_MODE_WRITE})
    {
        auto image = numbered_sectors(4);
        MemFile file(image);
        drivewireDisk disk;
        REQUIRE(disk.mount(&file, DSK_TEST_FILE, image.size(), mode).is_success());

        if (mode == DISK_ACCESS_MODE_READ)
            CHECK(write_filled(disk, 1, 0x77).is_error());
        CHECK(write_filled(disk, 4, 0x77).is_error());
        CHECK(disk.get_media_status() == EOF_STATUS);
        CHECK(file.contents() == image);
        check_closed_once(disk, file);
    }
}

TEST_CASE("unmount closes the image once and leaves nothing to read")
{
    MemFile file(numbered_sectors(4));
    drivewireDisk disk;
    REQUIRE(disk.mount(&file, DSK_TEST_FILE, file.contents().size(), DISK_ACCESS_MODE_READ)
           .is_success());

    check_closed_once(disk, file);
    CHECK_FALSE(disk.device_active);
    CHECK_FALSE(disk.isMounted());
    CHECK(disk.get_media_status() == NO_MEDIA_STATUS);
    CHECK_FALSE(read_block(disk, 0).has_value());
    CHECK(write_filled(disk, 0, 0x77).is_error());
    CHECK(file.closes == 1);
}

TEST_CASE("mounting over a disk closes the old image once")
{
    auto first_image = numbered_sectors(4);
    auto second_image = numbered_sectors(8);
    MemFile first(first_image);
    MemFile second(second_image);
    drivewireDisk disk;

    REQUIRE(disk.mount(&first, DSK_TEST_FILE, first_image.size(), DISK_ACCESS_MODE_READ)
           .is_success());
    REQUIRE(disk.mount(&second, DSK_TEST_FILE, second_image.size(), DISK_ACCESS_MODE_READ)
           .is_success());
    CHECK(first.closes == 1);
    CHECK(second.closes == 0);
    CHECK(read_block(disk, 6) == sector_of(second_image, 6));
    check_closed_once(disk, second);
}

TEST_CASE("a DSK with a JVC header reads its sectors from after the header")
{
    for (const std::vector<uint8_t> &header :
         {std::vector<uint8_t>{0x12, 0x02},
          std::vector<uint8_t>{0x12, 0x01, 0x01, 0x01, 0x00}})
    {
        CAPTURE(header.size());
        auto image = jvc_sectors(4, header);
        MemFile file(image);
        drivewireDisk disk;
        REQUIRE(disk.mount(&file, DSK_TEST_FILE, image.size(), DISK_ACCESS_MODE_READ)
               .is_success());

        for (uint32_t lsn : {2, 0, 3, 1})
        {
            CAPTURE(lsn);
            CHECK(read_block(disk, lsn) == sector_of(image, lsn, header.size()));
        }
        CHECK_FALSE(read_block(disk, 4).has_value());
        CHECK(disk.get_media_status() == EOF_STATUS);
        check_closed_once(disk, file);
    }
}

TEST_CASE("a DSK write after a JVC header lands in its sector and leaves the header")
{
    const std::vector<uint8_t> header = {0x12, 0x02};
    auto image = jvc_sectors(4, header);
    MemFile file(image);
    drivewireDisk disk;
    REQUIRE(disk.mount(&file, DSK_TEST_FILE, image.size(), DISK_ACCESS_MODE_WRITE)
           .is_success());

    CHECK(write_filled(disk, 1, 0x77).is_success());
    std::vector<uint8_t> expected = image;
    std::fill_n(expected.begin() + header.size() + DRIVEWIRE_SECTOR_SIZE,
                DRIVEWIRE_SECTOR_SIZE, 0x77);
    CHECK(file.contents() == expected);
    CHECK(write_filled(disk, 4, 0x77).is_error());
    check_closed_once(disk, file);
}

TEST_CASE("a JVC header with other sector sizes or attribute bytes is refused")
{
    for (const std::vector<uint8_t> &header :
         {std::vector<uint8_t>{0x12, 0x01, 0x02}, std::vector<uint8_t>{0x12, 0x01, 0x00},
          std::vector<uint8_t>{0x12, 0x01, 0x01, 0x01, 0x01}})
    {
        CAPTURE(header.size());
        auto image = jvc_sectors(4, header);
        MemFile file(image);
        drivewireDisk disk;
        CHECK(disk.mount(&file, DSK_TEST_FILE, image.size(), DISK_ACCESS_MODE_READ)
                  .is_error());
    }
}

TEST_CASE("a DSK with more leftover bytes than a JVC header holds ignores them at the end")
{
    auto image = numbered_sectors(4);
    image.insert(image.end(), 128, 0x1A);
    MemFile file(image);
    drivewireDisk disk;
    REQUIRE(disk.mount(&file, DSK_TEST_FILE, image.size(), DISK_ACCESS_MODE_READ)
           .is_success());

    for (uint32_t lsn : {0, 3})
    {
        CAPTURE(lsn);
        CHECK(read_block(disk, lsn) == sector_of(image, lsn));
    }
    CHECK_FALSE(read_block(disk, 4).has_value());
    check_closed_once(disk, file);
}

TEST_CASE("a two-sided JVC image with a blank side 1 serves side 0 alone")
{
    for (uint8_t fill : {0x00, 0xFF, 0xE5})
    {
        CAPTURE(fill);
        auto image = two_sided_jvc(2, fill);
        MemFile file(image);
        drivewireDisk disk;
        REQUIRE(disk.mount(&file, DSK_TEST_FILE, image.size(), DISK_ACCESS_MODE_WRITE)
               .is_success());

        for (uint32_t lsn : {0, 17, 18, 35})
        {
            CAPTURE(lsn);
            const size_t sector = lsn < 18 ? lsn : lsn + 18;
            CHECK(read_block(disk, lsn) == sector_of(image, sector, 2));
        }
        CHECK_FALSE(read_block(disk, 36).has_value());

        CHECK(write_filled(disk, 20, 0x77).is_success());
        std::vector<uint8_t> expected = image;
        std::fill_n(expected.begin() + 2 + 38 * DRIVEWIRE_SECTOR_SIZE, DRIVEWIRE_SECTOR_SIZE,
                    0x77);
        CHECK(file.contents() == expected);
        check_closed_once(disk, file);
    }
}

TEST_CASE("a two-sided JVC image is served whole when side 1 isn't blank or it is OS-9")
{
    auto data = two_sided_jvc(2, 0x00);
    data[2 + 54 * DRIVEWIRE_SECTOR_SIZE + 9] = 0x01;
    auto mixed = two_sided_jvc(2, 0x00);
    std::fill_n(mixed.begin() + 2 + 54 * DRIVEWIRE_SECTOR_SIZE, DRIVEWIRE_SECTOR_SIZE, 0xFF);
    auto os9 = two_sided_jvc(2, 0x00);
    os9[2] = 0x00;
    os9[3] = 0x00;
    os9[4] = 72;

    for (const auto &image : {data, mixed, two_sided_jvc(2, 0x55), os9})
    {
        MemFile file(image);
        drivewireDisk disk;
        REQUIRE(disk.mount(&file, DSK_TEST_FILE, image.size(), DISK_ACCESS_MODE_READ)
               .is_success());

        for (uint32_t lsn : {0, 18, 71})
        {
            CAPTURE(lsn);
            CHECK(read_block(disk, lsn) == sector_of(image, lsn, 2));
        }
        CHECK_FALSE(read_block(disk, 72).has_value());
        check_closed_once(disk, file);
    }
}

TEST_CASE("a two-sided JVC image is served whole when a sampled side-1 sector holds data")
{
    for (size_t track : {0, 8, 17, 25, 34})
    {
        CAPTURE(track);
        auto image = two_sided_jvc(35, 0xFF);
        image[2 + (track * 2 + 1) * 18 * DRIVEWIRE_SECTOR_SIZE + 100] = 0x42;
        MemFile file(image);
        drivewireDisk disk;
        REQUIRE(disk.mount(&file, DSK_TEST_FILE, image.size(), DISK_ACCESS_MODE_READ)
               .is_success());

        CHECK(read_block(disk, 18) == sector_of(image, 18, 2));
        CHECK(read_block(disk, 1259) == sector_of(image, 1259, 2));
        check_closed_once(disk, file);
    }
}

TEST_CASE("a VHD has no JVC header: extra bytes at the end are ignored")
{
    auto image = numbered_sectors(4);
    image.push_back(0x12);
    image.push_back(0x02);
    MemFile file(image);
    drivewireDisk disk;
    REQUIRE(disk.mount(&file, VHD_TEST_FILE, image.size(), DISK_ACCESS_MODE_READ)
           .is_success());

    for (uint32_t lsn : {0, 3})
    {
        CAPTURE(lsn);
        CHECK(read_block(disk, lsn) == sector_of(image, lsn));
    }
    CHECK_FALSE(read_block(disk, 4).has_value());
    check_closed_once(disk, file);
}

TEST_CASE("VDK sectors start at LSN 1, after the header")
{
    auto image = vdk_sectors(4);
    MemFile file(image);
    drivewireDisk disk;
    REQUIRE(disk.mount(&file, VDK_TEST_FILE, image.size(), DISK_ACCESS_MODE_READ)
           .is_success());
    CHECK(disk.device_active);

    for (uint32_t lsn : {3, 1, 2, 4, 4})
    {
        CAPTURE(lsn);
        CHECK(read_block(disk, lsn) == sector_of(image, lsn - 1, VDK_HEADER_SIZE));
    }
    CHECK_FALSE(read_block(disk, 5).has_value());
    CHECK(disk.get_media_status() == EOF_STATUS);
    check_closed_once(disk, file);
}

TEST_CASE("a VDK write lands in its sector, and one past the end is refused")
{
    auto image = vdk_sectors(4);
    MemFile file(image);
    drivewireDisk disk;
    REQUIRE(disk.mount(&file, VDK_TEST_FILE, image.size(), DISK_ACCESS_MODE_WRITE)
           .is_success());

    CHECK(write_filled(disk, 2, 0x77).is_success());
    CHECK(file.unflushed == 0);
    CHECK(write_filled(disk, 5, 0x77).is_error());

    std::vector<uint8_t> expected = image;
    std::fill_n(expected.begin() + VDK_HEADER_SIZE + DRIVEWIRE_SECTOR_SIZE, DRIVEWIRE_SECTOR_SIZE, 0x77);
    CHECK(file.contents() == expected);
    CHECK(read_block(disk, 2) == std::vector<uint8_t>(DRIVEWIRE_SECTOR_SIZE, 0x77));
    check_closed_once(disk, file);
}

TEST_CASE("a VDK write to a read-only mount is refused")
{
    auto image = vdk_sectors(4);
    MemFile file(image);
    drivewireDisk disk;
    REQUIRE(disk.mount(&file, VDK_TEST_FILE, image.size(), DISK_ACCESS_MODE_READ)
           .is_success());

    CHECK(write_filled(disk, 2, 0x77).is_error());
    CHECK(disk.get_media_status() == EOF_STATUS);
    CHECK(file.contents() == image);
    check_closed_once(disk, file);
}

TEST_CASE("a .dmk mounts on either access mode and its blocks read back as stored")
{
    for (auto mode : {DISK_ACCESS_MODE_READ, DISK_ACCESS_MODE_WRITE})
    {
        auto image = dmk_image(4, 100);
        MemFile file(image);
        drivewireDisk disk;
        REQUIRE(disk.mount(&file, DMK_TEST_FILE, image.size(), mode).is_success());

        for (uint32_t lsn : {2, 0, 3, 1})
        {
            CAPTURE(lsn);
            CHECK(read_block(disk, lsn) == sector_of(image, lsn));
        }
        check_closed_once(disk, file);
    }
}

TEST_CASE("a DMK's last block is its tail padded with zeros, and the next is EOF")
{
    auto image = dmk_image(4, 100);
    MemFile file(image);
    drivewireDisk disk;
    REQUIRE(disk.mount(&file, DMK_TEST_FILE, image.size(), DISK_ACCESS_MODE_READ)
           .is_success());

    std::vector<uint8_t> last = slice(image, 4 * DRIVEWIRE_SECTOR_SIZE, 100);
    last.resize(DRIVEWIRE_SECTOR_SIZE, 0);
    CHECK(read_block(disk, 4) == last);
    CHECK(read_block(disk, 3) == sector_of(image, 3));
    CHECK(read_block(disk, 4) == last);
    CHECK_FALSE(read_block(disk, 5).has_value());
    CHECK(disk.get_media_status() == EOF_STATUS);
    check_closed_once(disk, file);
}

TEST_CASE("a DMK on a writable mount takes block writes where they land in the file")
{
    auto image = dmk_image(4, 100);
    MemFile file(image);
    drivewireDisk disk;
    REQUIRE(disk.mount(&file, DMK_TEST_FILE, image.size(), DISK_ACCESS_MODE_WRITE)
           .is_success());

    auto expected = image;
    for (uint32_t lsn : {3, 1})
    {
        CAPTURE(lsn);
        CHECK(write_filled(disk, lsn, 0x77).is_success());
        std::fill_n(expected.begin() + lsn * DRIVEWIRE_SECTOR_SIZE, DRIVEWIRE_SECTOR_SIZE, 0x77);
        CHECK(read_block(disk, lsn) == ByteBuffer(DRIVEWIRE_SECTOR_SIZE, 0x77));
    }
    CHECK(read_block(disk, 2) == sector_of(image, 2));
    CHECK(file.contents() == expected);
    check_closed_once(disk, file);
}

TEST_CASE("a write to a DMK's last block keeps only its tail, so the file doesn't grow")
{
    auto image = dmk_image(4, 100);
    MemFile file(image);
    drivewireDisk disk;
    REQUIRE(disk.mount(&file, DMK_TEST_FILE, image.size(), DISK_ACCESS_MODE_WRITE)
           .is_success());

    CHECK(write_filled(disk, 4, 0x77).is_success());
    auto expected = image;
    std::fill(expected.begin() + 4 * DRIVEWIRE_SECTOR_SIZE, expected.end(), 0x77);
    CHECK(file.contents() == expected);

    ByteBuffer last(DRIVEWIRE_SECTOR_SIZE, 0);
    std::fill_n(last.begin(), 100, 0x77);
    CHECK(read_block(disk, 4) == last);
    CHECK(write_filled(disk, 5, 0x77).is_error());
    CHECK(disk.get_media_status() == EOF_STATUS);
    CHECK(file.contents() == expected);
    check_closed_once(disk, file);
}

TEST_CASE("a DMK refuses writes on a read-only mount, or on any mount when it is write-protected")
{
    for (bool isProtected : {false, true})
    {
        for (auto mode : {DISK_ACCESS_MODE_READ, DISK_ACCESS_MODE_WRITE})
        {
            if (!isProtected && mode == DISK_ACCESS_MODE_WRITE)
                continue;
            CAPTURE(isProtected);
            CAPTURE(mode);
            auto image = dmk_image(4, 100);
            if (isProtected)
                image[0] = 0xFF;
            MemFile file(image);
            drivewireDisk disk;
            REQUIRE(disk.mount(&file, DMK_TEST_FILE, image.size(), mode).is_success());

            for (uint32_t lsn : {0, 3, 4})
            {
                CAPTURE(lsn);
                CHECK(write_filled(disk, lsn, 0x77).is_error());
            }
            CHECK(read_block(disk, 3) == sector_of(image, 3));
            CHECK(file.contents() == image);
            check_closed_once(disk, file);
        }
    }
}

TEST_CASE("a DMK shorter than its header doesn't mount, and its image is left open")
{
    std::vector<uint8_t> image(15, 0);
    MemFile file(image);
    drivewireDisk disk;

    CHECK(disk.mount(&file, DMK_TEST_FILE, image.size(), DISK_ACCESS_MODE_READ).is_error());
    CHECK_FALSE(disk.isMounted());
    CHECK(file.closes == 0);
}

TEST_CASE("a .dmk lists as a DSK")
{
    CHECK(drivewireDisk::Formats::entryType(DMK_TEST_FILE) == MEDIATYPE_DSK);
}

TEST_CASE("a PMD 85 ROM module doesn't mount as a disk, and its image is left open")
{
    auto image = make_image(32_kB);
    MemFile file(image);
    drivewireDisk disk;

    CHECK(disk.mount(&file, MRM_TEST_FILE, image.size(), DISK_ACCESS_MODE_READ).is_error());
    CHECK_FALSE(disk.device_active);
    CHECK(file.closes == 0);
    CHECK_FALSE(file.usedAfterClose);
}

TEST_CASE("a .cas mounts as a Disk BASIC disk holding the tape's file")
{
    auto payload = make_image(300);
    auto tape = cas_with_file("HELLO", payload);
    MemFile file(tape);
    drivewireDisk disk;
    REQUIRE(disk.mount(&file, CAS_TEST_FILE, tape.size(), DISK_ACCESS_MODE_READ)
           .is_success());
    CHECK(disk.device_active);

    auto directory = read_block(disk, DECB_LSN_DIR_FIRST);
    REQUIRE(directory.has_value());
    CHECK(std::string(directory->begin(), directory->begin() + 11) == "HELLO   DAT");
    CHECK((*directory)[11] == 1);    // data
    CHECK((*directory)[12] == 0xFF); // ASCII
    CHECK((*directory)[DECB_DIRENT_SIZE] == 0xFF); // no second entry

    uint32_t first_lsn = granule_lsn((*directory)[13]);
    CHECK(read_block(disk, first_lsn) == slice(payload, 0, DRIVEWIRE_SECTOR_SIZE));
    auto second = read_block(disk, first_lsn + 1);
    REQUIRE(second.has_value());
    CHECK(slice(*second, 0, 300 - DRIVEWIRE_SECTOR_SIZE)
          == slice(payload, DRIVEWIRE_SECTOR_SIZE, 300 - DRIVEWIRE_SECTOR_SIZE));

    auto name = read_block(disk, DECB_LSN_DISKNAME);
    REQUIRE(name.has_value());
    CHECK(std::string((const char *)name->data()) == "tape");

    CHECK_FALSE(read_block(disk, DECB_TOTAL_SECTORS).has_value());
    CHECK(disk.get_media_status() == EOF_STATUS);
    check_closed_once(disk, file);
}

TEST_CASE("a .cas refuses writes, even on a writable mount")
{
    auto tape = cas_with_file("HELLO", make_image(300));
    MemFile file(tape);
    drivewireDisk disk;
    REQUIRE(disk.mount(&file, CAS_TEST_FILE, tape.size(), DISK_ACCESS_MODE_WRITE)
           .is_success());

    CHECK(write_filled(disk, DECB_LSN_DIR_FIRST, 0x77).is_error());
    CHECK(write_filled(disk, 0, 0x77).is_error());
    CHECK(file.contents() == tape);
    check_closed_once(disk, file);
}

TEST_CASE("a .cas holding no file doesn't mount, and its image is left open")
{
    std::vector<uint8_t> tape(512, CAS_LEADER_BYTE);
    MemFile file(tape);
    drivewireDisk disk;
    CHECK(disk.mount(&file, CAS_TEST_FILE, tape.size(), DISK_ACCESS_MODE_READ)
         .is_error());
    CHECK_FALSE(disk.device_active);
    CHECK_FALSE(disk.isMounted());
    CHECK(file.closes == 0);
    disk.unmount();
    CHECK(file.closes == 0);
}

TEST_CASE("an image with an unknown extension doesn't mount, and its image is left open")
{
    std::vector<uint8_t> image(512, 0);
    MemFile file(image);
    drivewireDisk disk;

    CHECK(disk.mount(&file, "drivewire_disk_test.xyz", image.size(), DISK_ACCESS_MODE_READ)
         .is_error());
    CHECK_FALSE(disk.device_active);
    CHECK_FALSE(disk.isMounted());
    CHECK(file.closes == 0);
    CHECK_FALSE(file.usedAfterClose);
    disk.unmount();
    CHECK(file.closes == 0);
}
