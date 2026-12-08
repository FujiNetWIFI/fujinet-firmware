#include "SIODiskTestSupport.h"

#include <new>

#include "sio/sioFuji.h"

namespace
{

#define CAS_TEST_FILE "sio_cassette_test.cas"

// sioDisk reaches the cassette through platformFuji, and a whole sioFuji won't
// link here, so only its cassette member is constructed.
class TestTape
{
public:
    TestTape()
    {
        SYSTEM_BUS.platformFuji = reinterpret_cast<sioFuji *>(_storage);
        _cassette = new (SYSTEM_BUS.platformFuji->cassette()) sioCassette();
    }
    ~TestTape()
    {
        _cassette->~sioCassette();
        SYSTEM_BUS.platformFuji = nullptr;
    }
    sioCassette *operator->() { return _cassette; }

private:
    alignas(sioFuji) uint8_t _storage[sizeof(sioFuji)] = {};
    sioCassette *_cassette;
};

std::vector<uint8_t> cas_image() { return filled(256, 0); }

void mount_tape(TestDisk &disk, MemFile &file)
{
    REQUIRE(disk.mount(&file, CAS_TEST_FILE, 256, DISK_ACCESS_MODE_READ).is_success());
}

} // namespace

TEST_CASE("ejecting a tape closes its image once")
{
    TestTape tape;
    MemFile file(cas_image());
    TestDisk disk;
    mount_tape(disk, file);
    CHECK(file.closes == 0);

    check_closed_once(disk, file);
    CHECK_FALSE(tape->is_mounted());
    check_closed_once(disk, file);
}

TEST_CASE("a tape mounted to record closes the image it won't use")
{
    TestTape tape;
    tape->set_buttons(true);
    MemFile file(cas_image());
    TestDisk disk;
    mount_tape(disk, file);
    CHECK(file.closes == 1);

    check_closed_once(disk, file);
}

TEST_CASE("mounting over a tape closes the old image once")
{
    TestTape tape;
    MemFile first(cas_image());
    MemFile second(cas_image());
    TestDisk disk;
    mount_tape(disk, first);
    mount_tape(disk, second);
    CHECK(first.closes == 1);
    CHECK(second.closes == 0);

    auto image = atr_image(10, 128);
    MemFile atr(image);
    REQUIRE(disk.mount(&atr, ATR_TEST_FILE, image.size(), DISK_ACCESS_MODE_READ)
            .is_success());
    CHECK(second.closes == 1);
    CHECK_FALSE(tape->is_mounted());

    check_closed_once(disk, atr);
    CHECK(first.closes == 1);
    CHECK(second.closes == 1);
}
