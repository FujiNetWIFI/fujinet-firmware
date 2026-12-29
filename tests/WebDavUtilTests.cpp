// Host tests for the WebDAV server's helpers (lib/http/webdav/dav_*.cpp).
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include "dav_util.h"
#include "dav_xml.h"

using namespace WebDav;

// utils.cpp can speak through SAM; nothing here does
int sam(int argc, char **argv) { return 0; }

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

TEST_CASE("A creation date is ISO 8601")
{
    CHECK(formatISO8601(0) == "1970-01-01T00:00:00Z");
    CHECK(formatISO8601(1795872837) == "2026-11-28T13:33:57Z");
}

TEST_CASE("Only a well-formed request body is read")
{
    CHECK(parseRequestXML(""));
    CHECK(parseRequestXML("<?xml version=\"1.0\"?><D:propfind xmlns:D=\"DAV:\"><D:allprop/></D:propfind>"));
    for (const char *body : {"text", "<a>", "<a></b>", "<D:propfind/>", "<a xmlns:x=\"\"/>",
                             "<!DOCTYPE a [<!ENTITY b \"b\">]><a>&b;</a>"})
    {
        CAPTURE(body);
        CHECK_FALSE(parseRequestXML(body));
    }
}

TEST_CASE("The properties of a request keep their namespaces")
{
    auto request = parseRequestXML(
        "<D:propertyupdate xmlns:D=\"DAV:\" xmlns:Z=\"urn:a&amp;b\"><D:set><D:prop>"
        "<Z:Win32FileAttributes>20<Z:inner/></Z:Win32FileAttributes><plain/>"
        "</D:prop></D:set><D:remove><D:prop><D:displayname/></D:prop></D:remove></D:propertyupdate>");
    REQUIRE(request);
    REQUIRE(request->properties.size() == 3);
    CHECK(request->properties[0] == "<N:Win32FileAttributes xmlns:N=\"urn:a&amp;b\"/>");
    CHECK(request->properties[1] == "<plain/>");
    CHECK(request->properties[2] == "<N:displayname xmlns:N=\"DAV:\"/>");
}
