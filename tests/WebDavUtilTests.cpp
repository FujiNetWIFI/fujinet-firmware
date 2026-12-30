// Host tests for the WebDAV server's helpers (lib/http/webdav/dav_*.cpp).
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include "dav_locks.h"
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

TEST_CASE("The scope and owner of a lock are read")
{
    auto request = parseRequestXML(
        "<D:lockinfo xmlns:D=\"DAV:\"><D:lockscope><D:shared/></D:lockscope>"
        "<D:locktype><D:write/></D:locktype>"
        "<D:owner>A &amp; B <D:href>x</D:href></D:owner></D:lockinfo>");
    REQUIRE(request);
    CHECK(request->isLock);
    CHECK(request->isSharedLock);
    CHECK(request->lockOwner == "A &amp; B <N:href xmlns:N=\"DAV:\">x</N:href>");
}

static Lock make_lock(const std::string &path, const char *token)
{
    Lock lock;
    lock.path = path;
    lock.token = token;
    lock.expires = 100;
    return lock;
}

static Lock make_deep_lock(const char *path, const char *token)
{
    Lock lock = make_lock(path, token);
    lock.deep = true;
    return lock;
}

static Lock make_shared_lock(const char *path, const char *token)
{
    Lock lock = make_lock(path, token);
    lock.shared = true;
    return lock;
}

TEST_CASE("Locks conflict where they overlap, unless both are shared")
{
    LockTable locks;
    CHECK(locks.acquire(make_lock("/sd/a/file", "one"), 0) == LockResult::Granted);
    CHECK(locks.acquire(make_lock("/sd/A/FILE", "two"), 0) == LockResult::Conflict);
    CHECK(locks.acquire(make_deep_lock("/sd/a", "two"), 0) == LockResult::Conflict);
    CHECK(locks.acquire(make_lock("/sd/a", "two"), 0) == LockResult::Granted);
    CHECK(locks.acquire(make_shared_lock("/sd/a/file2", "three"), 0) == LockResult::Granted);
    CHECK(locks.acquire(make_shared_lock("/sd/a/file2", "four"), 0) == LockResult::Granted);
    CHECK(locks.acquire(make_lock("/sd/a/file2", "five"), 0) == LockResult::Conflict);
    CHECK(locks.acquire(make_lock("/sd/a/file", "six"), 100) == LockResult::Granted);
}

TEST_CASE("A lock blocks those without its token")
{
    LockTable locks;
    locks.acquire(make_deep_lock("/sd/deep", "deep"), 0);
    locks.acquire(make_lock("/sd/dir/file", "file"), 0);
    CHECK(locks.blocks("/sd/deep/a/b", {}, 0));
    CHECK_FALSE(locks.blocks("/sd/deep/a/b", {"deep"}, 0));
    CHECK_FALSE(locks.blocks("/sd/deeper", {}, 0));
    CHECK(locks.blocks("/sd/dir", {"deep"}, 0));
    CHECK_FALSE(locks.blocks("/sd/dir", {"file"}, 0));
    CHECK_FALSE(locks.blocks("/sd/dir", {}, 100));
    locks.releaseWithin("/sd/deep");
    CHECK_FALSE(locks.blocks("/sd/deep", {}, 0));
}

TEST_CASE("A lock is refreshed until it runs out")
{
    LockTable locks;
    locks.acquire(make_lock("/sd/file", "token"), 0);
    CHECK(locks.holds("token", "/sd/file", 0));
    CHECK_FALSE(locks.holds("token", "/sd/other", 0));
    CHECK(locks.refresh("other", "/sd/file", 0, 200).is_error());
    CHECK(locks.refresh("token", "/sd/file", 0, 200).is_success());
    CHECK(locks.holds("token", "/sd/file", 150));
    CHECK(locks.refresh("token", "/sd/file", 200, 400).is_error());
}

TEST_CASE("The table of locks is limited")
{
    LockTable locks;
    for (size_t index = 0; index < LockTable::MAX_LOCKS; index++)
    {
        Lock lock = make_lock("/sd/" + std::to_string(index), "token");
        CHECK(locks.acquire(lock, 0) == LockResult::Granted);
    }
    CHECK(locks.acquire(make_lock("/sd/more", "token"), 0) == LockResult::TableFull);
    CHECK(locks.acquire(make_lock("/sd/more", "token"), 100) == LockResult::Granted);
}

TEST_CASE("If headers")
{
    auto lists = parseIfHeader("</dav/a> (<urn:x> [W/\"tag\"]) (Not <DAV:no-lock>)");
    REQUIRE(lists);
    REQUIRE(lists->size() == 2);
    CHECK((*lists)[1].resource == "/dav/a");
    CHECK((*lists)[0].conditions[0].value == "urn:x");
    CHECK((*lists)[0].conditions[1].isETag);
    CHECK((*lists)[0].conditions[1].value == "tag");
    CHECK((*lists)[1].conditions[0].negated);

    for (const char *header :
         {"", "()", "(", "(<a>", "(<a)", "<a>", "text", "(text)", "(Not)", "(<a>) x"})
    {
        CAPTURE(header);
        CHECK_FALSE(parseIfHeader(header));
    }
}

TEST_CASE("Lock timeouts")
{
    CHECK(parseLockTimeout("") == 600);
    CHECK(parseLockTimeout("Second-120") == 120);
    CHECK(parseLockTimeout("Infinite, Second-4100000000") == 3600);
    CHECK(parseLockTimeout("Second-99999999999") == 3600);
    CHECK(parseLockTimeout("Second-0") == 600);
}
