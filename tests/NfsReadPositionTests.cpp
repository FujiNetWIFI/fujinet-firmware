#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include "NfsReadPositionFake.h"

TEST_CASE("nfs_read() moves the file position whatever the read size")
{
    nfs_fake_open(10000, 1000);

    CHECK(nfs_fake_read(999) == 999); // below the server's maximum
    CHECK(nfs_fake_position() == 999);
    CHECK(nfs_fake_read(1000) == 1000); // exactly the maximum
    CHECK(nfs_fake_position() == 1999);
    CHECK(nfs_fake_read(2500) == 2500); // split into three
    CHECK(nfs_fake_position() == 4499);
}

TEST_CASE("nfs_read() past the end stops there")
{
    nfs_fake_open(2500, 1000);

    CHECK(nfs_fake_read(5000) == 2500);
    CHECK(nfs_fake_position() == 2500);
    CHECK(nfs_fake_read(5000) == 0);
}

TEST_CASE("nfs_pread() leaves the file position alone")
{
    nfs_fake_open(10000, 1000);

    CHECK(nfs_fake_pread(100, 500) == 100);
    CHECK(nfs_fake_pread(2500, 500) == 2500);
    CHECK(nfs_fake_position() == 0);
}
