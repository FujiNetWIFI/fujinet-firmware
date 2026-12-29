#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <cerrno>
#include <cstdio>

#include "fnFileMem.h"

namespace
{

struct SeekProbe : FileHandlerMem
{
    using FileHandler::seek_target;
};

} // namespace

TEST_CASE("a seek starts at the beginning, the position or the end")
{
    long target = 0;
    CHECK(SeekProbe::seek_target(5, SEEK_SET, 10, 100, &target).is_success());
    CHECK(target == 5);
    CHECK(SeekProbe::seek_target(-4, SEEK_CUR, 10, 100, &target).is_success());
    CHECK(target == 6);
    CHECK(SeekProbe::seek_target(-1, SEEK_END, 10, 100, &target).is_success());
    CHECK(target == 99);
    CHECK(SeekProbe::seek_target(20, SEEK_END, 10, 100, &target).is_success());
    CHECK(target == 120);
}

TEST_CASE("an impossible seek is refused and changes nothing")
{
    long target = 7;
    errno = 0;
    CHECK(SeekProbe::seek_target(-1, SEEK_SET, 10, 100, &target).is_error());
    CHECK(errno == EINVAL);
    CHECK(SeekProbe::seek_target(-11, SEEK_CUR, 10, 100, &target).is_error());
    CHECK(SeekProbe::seek_target(-101, SEEK_END, 10, 100, &target).is_error());
    CHECK(SeekProbe::seek_target(0, 99, 10, 100, &target).is_error());
    CHECK(target == 7);
}

TEST_CASE("the end of a file of unknown size cannot be found")
{
    long target = 7;
    CHECK(SeekProbe::seek_target(5, SEEK_END, 10, -1, &target).is_error());
    CHECK(SeekProbe::seek_target(5, SEEK_CUR, 10, -1, &target).is_success());
    CHECK(target == 15);
}

TEST_CASE("a file in memory seeks back from its end")
{
    FileHandlerMem file;
    REQUIRE(file.write("abcdef", 1, 6) == 6);

    char last[2] = {};
    REQUIRE(file.seek(-2, SEEK_END) == 0);
    CHECK(file.read(last, 1, 2) == 2);
    CHECK(last[0] == 'e');
    CHECK(last[1] == 'f');
}
