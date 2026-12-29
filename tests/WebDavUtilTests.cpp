// Host tests for the WebDAV server's helpers (lib/http/webdav/dav_util.cpp).
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include "dav_util.h"

using namespace WebDav;

static void check_partial(const char *header, size_t size, size_t first, size_t last)
{
    ByteRange range{};
    CAPTURE(header);
    CHECK(parseRange(header, size, range) == RangeResult::Partial);
    CHECK(range.first == first);
    CHECK(range.last == last);
}

TEST_CASE("A single range is served, cut to the file")
{
    check_partial("bytes=0-0", 100, 0, 0);
    check_partial("bytes=10-19", 100, 10, 19);
    check_partial("bytes=90-500", 100, 90, 99);
    check_partial("bytes=90-", 100, 90, 99);
    check_partial("bytes=-10", 100, 90, 99);
    check_partial("bytes=-500", 100, 0, 99);
}

TEST_CASE("A range past the end can't be satisfied")
{
    ByteRange range{};
    for (const char *header : {"bytes=100-", "bytes=100-200", "bytes=-0"})
        CHECK(parseRange(header, 100, range) == RangeResult::Unsatisfiable);
    CHECK(parseRange("bytes=0-", 0, range) == RangeResult::Unsatisfiable);
    CHECK(parseRange("bytes=-5", 0, range) == RangeResult::Unsatisfiable);
}

TEST_CASE("Anything else gets the whole file")
{
    ByteRange range{};
    for (const char *header : {"", "bytes=", "bytes=-", "bytes=5", "bytes=9-2", "bytes=a-b",
                               "bytes=0-1,5-6", "lines=0-5", "bytes= 0-5", "bytes=0--5",
                               "bytes=0-99999999999999999999999"})
    {
        CAPTURE(header);
        CHECK(parseRange(header, 100, range) == RangeResult::WholeFile);
    }
}
