// lib/http/webdav: files move through /dav on the ESP32 server (#1839). The
// server is the checkout's own code over Meatloaf's FlashMFile, built by
// webdav_transfer_test.py; WEBDAV_TEST_ROOT is the directory it serves.
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "fake_httpd.h"
#include "handler.h"
#include "lwip/sockets.h"

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <future>
#include <memory>
#include <random>
#include <regex>
#include <sstream>
#include <string>

static std::unique_ptr<WebDav::Server> server;

static const std::string CONFIG =
    "[General]\ndevicename=FujiNet\nhsioindex=8\n\n[Host1]\ntype=SD\nname=SD\n";

static std::string root()
{
    static std::string dir;
    if (dir.empty())
    {
        const char *env = std::getenv("WEBDAV_TEST_ROOT");
        REQUIRE_MESSAGE(env != nullptr, "WEBDAV_TEST_ROOT is not set");
        dir = env;
        std::ofstream(dir + "/fnconfig.ini", std::ios::binary) << CONFIG;
        server = webdav_register(nullptr, "/dav", dir.c_str());
    }
    return dir;
}

static std::string slurp(const std::string &path)
{
    std::ifstream f(path, std::ios::binary);
    std::stringstream s;
    s << f.rdbuf();
    return s.str();
}

// Bodies are compared through a bool so a failure does not print 40 KB of bytes.
static bool same(const std::string &a, const std::string &b) { return a == b; }

static std::string random_bytes(size_t n)
{
    std::string s(n, '\0');
    std::mt19937 rng(1839);
    for (auto &c : s)
        c = (char)(rng() & 0xff);
    return s;
}

TEST_CASE("GET of an existing file returns its contents")
{
    root();
    Exchange e;
    CHECK(request(HTTP_GET, "/dav/fnconfig.ini", e) == 200);
    CHECK(e.resp_body == CONFIG);
}

TEST_CASE("PUT stores a file, GET reads it back, PUT again replaces it")
{
    std::string dir = root();
    std::string big = random_bytes(40000);
    {
        Exchange e;
        e.req_body = big;
        int status = request(HTTP_PUT, "/dav/upload.bin", e);
        CHECK((status == 201 || status == 200));
        CHECK(same(slurp(dir + "/upload.bin"), big));
    }
    {
        Exchange e;
        CHECK(request(HTTP_GET, "/dav/upload.bin", e) == 200);
        CHECK(same(e.resp_body, big));
    }
    {
        std::string smaller = big.substr(0, 1000);
        Exchange e;
        e.req_body = smaller;
        CHECK(request(HTTP_PUT, "/dav/upload.bin", e) == 200);
        CHECK(same(slurp(dir + "/upload.bin"), smaller));
    }
}

TEST_CASE("GET of a missing file is 404")
{
    root();
    Exchange e;
    CHECK(request(HTTP_GET, "/dav/missing.ini", e) == 404);
}

TEST_CASE("Depth 0 PROPFIND on a file reports its size")
{
    root();
    std::string body = random_bytes(40000);
    {
        Exchange e;
        e.req_body = body;
        request(HTTP_PUT, "/dav/sized.bin", e);
    }
    Exchange e;
    e.req_headers["depth"] = "0";
    CHECK(request(HTTP_PROPFIND, "/dav/sized.bin", e) == 207);
    CHECK(e.resp_body.find("<D:getcontentlength>40000</D:getcontentlength>") != std::string::npos);
}

static std::string chunked(const std::string &body, size_t chunk_size)
{
    std::ostringstream out;
    for (size_t at = 0; at < body.size(); at += chunk_size)
    {
        std::string part = body.substr(at, chunk_size);
        out << std::hex << part.size() << "\r\n" << part << "\r\n";
    }
    out << "0\r\n\r\n";
    return out.str();
}

static int put_chunked(const std::string &uri, const std::string &framed, Exchange &e)
{
    e.req_headers["transfer-encoding"] = "Chunked";
    e.req_body = framed;
    return request(HTTP_PUT, uri, e);
}

static bool exists(const std::string &path) { return std::ifstream(path).good(); }

TEST_CASE("PUT of a chunked body stores all of it")
{
    std::string dir = root();
    std::string body = random_bytes(40000);
    for (size_t chunk_size : {1000, 5000, 40000})
    {
        Exchange e;
        int status = put_chunked("/dav/chunked.bin", chunked(body, chunk_size), e);
        CHECK((status == 201 || status == 200));
        CHECK_FALSE(e.closed);
        CHECK(same(slurp(dir + "/chunked.bin"), body));
    }
}

TEST_CASE("PUT from macOS is answered before the end of its chunks arrives")
{
    std::string dir = root();
    std::string body = random_bytes(3000);
    std::string framed = chunked(body, 3000);
    framed.resize(framed.size() - strlen("\r\n0\r\n\r\n"));
    Exchange e;
    e.req_headers["x-expected-entity-length"] = "3000";
    CHECK(put_chunked("/dav/finder.bin", framed, e) == 201);
    CHECK(e.closed);
    CHECK(same(slurp(dir + "/finder.bin"), body));
}

TEST_CASE("The end of a chunked body is read once the PUT is answered")
{
    std::string dir = root();
    std::string body = random_bytes(3000);
    std::string framed = chunked(body, 3000);
    size_t data_end = framed.size() - strlen("\r\n0\r\n\r\n");
    // All of it may already be here, or only part, or none
    for (size_t early : {framed.size(), data_end + 3, data_end})
    {
        CAPTURE(early);
        Exchange upload;
        upload.req_headers["x-expected-entity-length"] = "3000";
        upload.req_rest = framed.substr(early);
        int status = put_chunked("/dav/finder.bin", framed.substr(0, early), upload);
        CHECK((status == 201 || status == 200));
        CHECK_FALSE(upload.closed);
        CHECK_FALSE(upload.reset);
        CHECK(same(slurp(dir + "/finder.bin"), body));

        Exchange next;
        CHECK(request(HTTP_OPTIONS, "/dav/", next) == 200);
        CHECK_FALSE(next.stale);
    }
}

TEST_CASE("The connection is closed when its timeout cannot be set or restored")
{
    std::string dir = root();
    std::string body = random_bytes(3000);
    for (int failing : {1, 2})
    {
        CAPTURE(failing);
        Exchange upload;
        upload.req_headers["x-expected-entity-length"] = "3000";
        setsockopt_failing = failing;
        int status = put_chunked("/dav/finder.bin", chunked(body, 3000), upload);
        CHECK(setsockopt_failing == 0);
        CHECK((status == 201 || status == 200));
        CHECK(upload.closed);
        CHECK(same(slurp(dir + "/finder.bin"), body));
    }
}

TEST_CASE("The start of a chunked body is not left for the next request")
{
    std::string dir = root();
    std::string body = "DELETE /dav/keep.txt HTTP/1.1\r\n\r\n";
    Exchange upload;
    int status = put_chunked("/dav/request.txt", chunked(body, 3000), upload);
    CHECK((status == 201 || status == 200));
    CHECK_FALSE(upload.closed);
    CHECK(same(slurp(dir + "/request.txt"), body));

    Exchange next;
    CHECK(request(HTTP_OPTIONS, "/dav/", next) == 200);
    CHECK_FALSE(next.stale);
}

TEST_CASE("PUT of a broken chunked body is refused and leaves no file")
{
    std::string dir = root();
    for (std::string framed : {"zz\r\nabc\r\n0\r\n\r\n", "3\r\nabcdef\r\n0\r\n\r\n",
                               "-3\r\nabc\r\n0\r\n\r\n", "10\r\nabc"})
    {
        Exchange e;
        CHECK(put_chunked("/dav/broken.bin", framed, e) == 400);
        CHECK(e.closed);
        CHECK_FALSE(exists(dir + "/broken.bin"));
    }
}

TEST_CASE("PUT that breaks off is refused and leaves no file")
{
    std::string dir = root();
    Exchange e;
    e.req_headers["content-length"] = "40000";
    e.req_body = random_bytes(20000);
    CHECK(request(HTTP_PUT, "/dav/short.bin", e) == 400);
    CHECK_FALSE(exists(dir + "/short.bin"));
}

TEST_CASE("PUT into a missing folder or onto a folder is refused")
{
    std::string dir = root();
    Exchange missing;
    missing.req_body = "data";
    CHECK(request(HTTP_PUT, "/dav/nofolder/file.txt", missing) == 409);
    CHECK_FALSE(exists(dir + "/nofolder"));

    Exchange made;
    CHECK(request(HTTP_MKCOL, "/dav/folder", made) == 201);
    Exchange onto;
    onto.req_body = "data";
    CHECK(request(HTTP_PUT, "/dav/folder", onto) == 405);
}

TEST_CASE("Expect: 100-continue is answered once, before the body is read")
{
    root();
    // Twice, as the second request reuses the connection
    for (int round = 0; round < 2; ++round)
    {
        Exchange e;
        e.req_headers["expect"] = "100-continue";
        int status = put_chunked("/dav/expect.bin", chunked("some data", 9), e);
        CHECK((status == 201 || status == 200));
        CHECK(e.continues == 1);
        CHECK(e.continue_early);
        CHECK(same(slurp(root() + "/expect.bin"), "some data"));
    }
}

TEST_CASE("GET reports the length and serves ranges")
{
    root();
    {
        Exchange e;
        CHECK(request(HTTP_GET, "/dav/fnconfig.ini", e) == 200);
        CHECK(e.resp_headers["content-length"] == std::to_string(CONFIG.size()));
        CHECK(e.resp_headers["etag"].size() == 40);
    }
    {
        Exchange e;
        e.req_headers["range"] = "bytes=10-19";
        CHECK(request(HTTP_GET, "/dav/fnconfig.ini", e) == 206);
        CHECK(e.resp_body == CONFIG.substr(10, 10));
        CHECK(e.resp_headers["content-range"] == "bytes 10-19/" + std::to_string(CONFIG.size()));
    }
    {
        Exchange e;
        e.req_headers["range"] = "bytes=9999-";
        CHECK(request(HTTP_GET, "/dav/fnconfig.ini", e) == 416);
        CHECK(e.resp_headers["content-range"] == "bytes */" + std::to_string(CONFIG.size()));
    }
}

TEST_CASE("GET of an empty file has a length of 0")
{
    std::string dir = root();
    std::ofstream(dir + "/empty.txt");
    Exchange e;
    CHECK(request(HTTP_GET, "/dav/empty.txt", e) == 200);
    CHECK(e.resp_headers["content-length"] == "0");
    CHECK(e.resp_body.empty());
}

TEST_CASE("HEAD reports the length without a body")
{
    root();
    Exchange e;
    CHECK(request(HTTP_HEAD, "/dav/fnconfig.ini", e) == 200);
    CHECK(e.resp_headers["content-length"] == std::to_string(CONFIG.size()));
    CHECK(e.resp_body.empty());
}

TEST_CASE("ETag covers the whole digest")
{
    root();
    for (int idx = 0; idx < 300; ++idx)
    {
        std::string uri = "/dav/etag" + std::to_string(idx);
        std::ofstream(root() + uri.substr(4));
        Exchange e;
        REQUIRE(request(HTTP_HEAD, uri, e) == 200);
        REQUIRE(e.resp_headers["etag"].size() == 40);
    }
}

TEST_CASE("A name keeps its plus and hash, and one MFile would cut short is refused")
{
    std::string dir = root();
    Exchange plus;
    plus.req_body = "plus";
    CHECK(request(HTTP_PUT, "/dav/a+b.txt", plus) == 201);
    CHECK(slurp(dir + "/a+b.txt") == "plus");

    Exchange question;
    question.req_body = "data";
    CHECK(request(HTTP_PUT, "/dav/c%3Fd.txt", question) == 403);
    CHECK_FALSE(exists(dir + "/c"));

    // "disk" is what is left of these names in a URL
    std::ofstream(dir + "/disk") << "other";
    Exchange folder, put, get, list, removed;
    CHECK(request(HTTP_MKCOL, "/dav/disk%23s", folder) == 201);
    put.req_body = "hash";
    CHECK(request(HTTP_PUT, "/dav/disk%23s/%232%23.txt", put) == 201);
    CHECK(slurp(dir + "/disk#s/#2#.txt") == "hash");
    CHECK(request(HTTP_GET, "/dav/disk%23s/%232%23.txt", get) == 200);
    CHECK(get.resp_body == "hash");

    list.req_headers["depth"] = "1";
    CHECK(request(HTTP_PROPFIND, "/dav/disk%23s", list) == 207);
    CHECK(list.resp_body.find("/dav/disk%23s/%232%23.txt</D:href>") != std::string::npos);
    CHECK(list.resp_body.find("<D:getcontentlength>4<") != std::string::npos);

    CHECK(request(HTTP_DELETE, "/dav/disk%23s", removed) / 100 == 2);
    CHECK_FALSE(exists(dir + "/disk#s"));
    CHECK(slurp(dir + "/disk") == "other");
}

static void write_file(const std::string &path, const std::string &body)
{
    std::filesystem::create_directories(std::filesystem::path(path).parent_path());
    std::ofstream(path, std::ios::binary) << body;
}

static int transfer(http_method method, const std::string &from, const std::string &to,
                    const char *overwrite = "T")
{
    Exchange e;
    e.req_headers["host"] = "fujinet.local";
    e.req_headers["destination"] = to;
    e.req_headers["overwrite"] = overwrite;
    return request(method, from, e);
}

static bool contains(const std::string &text, const std::string &part)
{
    return text.find(part) != std::string::npos;
}

TEST_CASE("PROPFIND lists a folder in valid XML")
{
    std::string dir = root();
    write_file(dir + "/list/a & <b>.txt", "12345");
    write_file(dir + "/list/sub/inner.txt", "1");
    Exchange e;
    e.req_headers["depth"] = "1";
    e.req_body = "<propfind xmlns=\"DAV:\"><allprop/></propfind>";
    REQUIRE(request(HTTP_PROPFIND, "/dav/list", e) == 207);
    CHECK(contains(e.resp_body, "<D:href>/dav/list/</D:href>"));
    CHECK(contains(e.resp_body, "<D:href>/dav/list/sub/</D:href>"));
    CHECK(contains(e.resp_body, "<D:displayname>a &amp; &lt;b&gt;.txt</D:displayname>"));
    CHECK_FALSE(contains(e.resp_body, "inner.txt"));
    size_t created = e.resp_body.find("<D:creationdate>");
    CHECK(e.resp_body[created + strlen("<D:creationdate>2026-01-01")] == 'T');
}

TEST_CASE("PROPFIND stops at a send that fails and closes the connection")
{
    std::string dir = root();
    for (int i = 0; i < 40; i++)
        write_file(dir + "/long/file" + std::to_string(i) + ".txt", "1");
    Exchange e;
    e.req_headers["depth"] = "1";
    send_failing = 2;
    CHECK(request(HTTP_PROPFIND, "/dav/long", e) == 207);
    CHECK(send_failing == 0);
    CHECK(e.closed);
    CHECK_FALSE(contains(e.resp_body, "</D:multistatus>"));
}

TEST_CASE("The connection is closed when an answer can't be sent")
{
    root();
    Exchange deep;
    deep.req_headers["depth"] = "infinity";
    send_failing = 1;
    CHECK(request(HTTP_PROPFIND, "/dav/", deep) == -1);
    CHECK(deep.closed);

    Exchange properties;
    properties.req_body = "<propertyupdate xmlns=\"DAV:\"><set><prop><a/></prop></set>"
                          "</propertyupdate>";
    send_failing = 1;
    CHECK(request(HTTP_PROPPATCH, "/dav/fnconfig.ini", properties) == -1);
    CHECK(properties.closed);

    Exchange missing;
    missing.req_headers["depth"] = "0";
    send_failing = 1;
    CHECK(request(HTTP_PROPFIND, "/dav/missing.txt", missing) == -1);
    CHECK(missing.closed);
}

TEST_CASE("PROPFIND of a folder alone has the space on the card")
{
    root();
    Exchange e;
    e.req_headers["depth"] = "0";
    REQUIRE(request(HTTP_PROPFIND, "/dav/", e) == 207);
    CHECK(contains(e.resp_body, "<D:quota-available-bytes>600</D:quota-available-bytes>"));
    CHECK(contains(e.resp_body, "<D:quota-used-bytes>400</D:quota-used-bytes>"));
}

TEST_CASE("PROPFIND of a whole tree and of malformed XML is refused")
{
    root();
    Exchange deep;
    deep.req_headers["depth"] = "infinity";
    CHECK(request(HTTP_PROPFIND, "/dav/", deep) == 403);
    CHECK(contains(deep.resp_body, "propfind-finite-depth"));

    Exchange malformed;
    malformed.req_headers["depth"] = "0";
    malformed.req_body = "<propfind>";
    CHECK(request(HTTP_PROPFIND, "/dav/fnconfig.ini", malformed) == 400);
}

TEST_CASE("PROPPATCH names the properties it was sent")
{
    root();
    Exchange e;
    e.req_body = "<D:propertyupdate xmlns:D=\"DAV:\" xmlns:Z=\"urn:ms\"><D:set><D:prop>"
                 "<Z:Win32LastModifiedTime>x</Z:Win32LastModifiedTime></D:prop></D:set></D:propertyupdate>";
    CHECK(request(HTTP_PROPPATCH, "/dav/fnconfig.ini", e) == 207);
    CHECK(contains(e.resp_body, "<N:Win32LastModifiedTime xmlns:N=\"urn:ms\"/>"));
}

TEST_CASE("COPY replaces its destination and MOVE takes the source away")
{
    std::string dir = root();
    write_file(dir + "/tree/one.txt", "one");
    write_file(dir + "/tree/deep/two.txt", "two");
    CHECK(transfer(HTTP_COPY, "/dav/tree", "http://fujinet.local/dav/copy") == 201);
    CHECK(slurp(dir + "/copy/deep/two.txt") == "two");

    write_file(dir + "/copy/stale.txt", "stale");
    CHECK(transfer(HTTP_COPY, "/dav/tree", "/dav/copy", "F") == 412);
    CHECK(exists(dir + "/copy/stale.txt"));
    CHECK(transfer(HTTP_COPY, "/dav/tree", "/dav/copy") == 204);
    CHECK_FALSE(exists(dir + "/copy/stale.txt"));

    CHECK(transfer(HTTP_MOVE, "/dav/copy", "/dav/moved") == 201);
    CHECK(slurp(dir + "/moved/one.txt") == "one");
    CHECK_FALSE(exists(dir + "/copy"));
}

TEST_CASE("A COPY or MOVE that can't be done leaves both ends alone")
{
    std::string dir = root();
    write_file(dir + "/keep/file.txt", "keep");
    write_file(dir + "/keep/sub/file.txt", "sub");
    for (http_method method : {HTTP_COPY, HTTP_MOVE})
    {
        CAPTURE(method);
        CHECK(transfer(method, "/dav/absent", "/dav/keep") == 404);
        CHECK(transfer(method, "/dav/keep", "/dav/keep") == 403);
        CHECK(transfer(method, "/dav/keep", "/dav/keep/inside") == 403);
        CHECK(transfer(method, "/dav/keep/sub", "/dav/keep") == 403);
        CHECK(transfer(method, "/dav/keep", "/dav/absent/keep") == 409);
        CHECK(transfer(method, "/dav/keep", "http://elsewhere/dav/other") == 400);
        CHECK(slurp(dir + "/keep/file.txt") == "keep");
        CHECK(slurp(dir + "/keep/sub/file.txt") == "sub");
    }
}

TEST_CASE("COPY and MOVE keep a hash in names")
{
    std::string dir = root();
    write_file(dir + "/set#1/disk #1.atr", "one");
    write_file(dir + "/set", "other");
    CHECK(transfer(HTTP_COPY, "/dav/set%231", "/dav/set%232") == 201);
    CHECK(slurp(dir + "/set#2/disk #1.atr") == "one");
    CHECK(transfer(HTTP_MOVE, "/dav/set%232/disk%20%231.atr", "/dav/set%232/%232.atr") == 201);
    CHECK(slurp(dir + "/set#2/#2.atr") == "one");
    CHECK_FALSE(exists(dir + "/set#2/disk #1.atr"));
    CHECK(transfer(HTTP_COPY, "/dav/set%231", "/dav/set%232") == 204);
    CHECK_FALSE(exists(dir + "/set#2/#2.atr"));
    CHECK(slurp(dir + "/set") == "other");
}

TEST_CASE("MOVE can change the case of a name")
{
    std::string dir = root();
    write_file(dir + "/readme.txt", "text");
    CHECK(transfer(HTTP_MOVE, "/dav/readme.txt", "/dav/README.TXT") == 201);
    CHECK(slurp(dir + "/README.TXT") == "text");
}

TEST_CASE("DELETE removes a folder and answers 404 the second time")
{
    std::string dir = root();
    write_file(dir + "/gone/deep/file.txt", "text");
    Exchange first, second;
    CHECK(request(HTTP_DELETE, "/dav/gone", first) == 204);
    CHECK_FALSE(exists(dir + "/gone"));
    CHECK(request(HTTP_DELETE, "/dav/gone", second) == 404);
}

static int lock_file(const std::string &uri, std::string &token,
                     const char *scope = "exclusive")
{
    Exchange exchange;
    exchange.req_headers["depth"] = "0";
    exchange.req_headers["timeout"] = "Second-60";
    exchange.req_body = std::string("<D:lockinfo xmlns:D=\"DAV:\"><D:lockscope><D:") + scope
        + "/></D:lockscope><D:locktype><D:write/></D:locktype>"
          "<D:owner>me</D:owner></D:lockinfo>";
    int status = request(HTTP_LOCK, uri, exchange);
    size_t start = exchange.resp_body.find("<D:locktoken><D:href>");
    token.clear();
    if (start != std::string::npos)
    {
        start += strlen("<D:locktoken><D:href>");
        token = exchange.resp_body.substr(start, exchange.resp_body.find('<', start) - start);
    }
    return status;
}

static int with_if(http_method method, const std::string &uri, const std::string &condition,
                   const std::string &destination = "")
{
    Exchange exchange;
    if (!condition.empty())
        exchange.req_headers["if"] = condition;
    exchange.req_headers["destination"] = destination;
    if (method == HTTP_PUT)
        exchange.req_body = "new";
    return request(method, uri, exchange);
}

TEST_CASE("Every lock gets its own version 4 UUID")
{
    std::string dir = root();
    write_file(dir + "/locks/one.txt", "1");
    write_file(dir + "/locks/two.txt", "2");
    std::string first, second;
    REQUIRE(lock_file("/dav/locks/one.txt", first) == 200);
    REQUIRE(lock_file("/dav/locks/two.txt", second) == 200);
    const std::regex uuid("opaquelocktoken:[0-9a-f]{8}-[0-9a-f]{4}-4[0-9a-f]{3}"
                          "-[89ab][0-9a-f]{3}-[0-9a-f]{12}");
    CHECK(std::regex_match(first, uuid));
    CHECK(std::regex_match(second, uuid));
    CHECK(first != second);
}

TEST_CASE("A locked file only changes for the holder of the lock")
{
    std::string dir = root();
    write_file(dir + "/locks/file.txt", "old");
    std::string token, other;
    REQUIRE(lock_file("/dav/locks/file.txt", token) == 200);
    CHECK(lock_file("/dav/locks/file.txt", other) == 423);

    CHECK(with_if(HTTP_PUT, "/dav/locks/file.txt", "") == 423);
    CHECK(with_if(HTTP_DELETE, "/dav/locks/file.txt", "") == 423);
    CHECK(with_if(HTTP_DELETE, "/dav/locks", "") == 423);
    CHECK(with_if(HTTP_MOVE, "/dav/locks/file.txt", "", "/dav/locks/moved.txt") == 423);
    CHECK(with_if(HTTP_COPY, "/dav/fnconfig.ini", "", "/dav/locks/file.txt") == 423);
    CHECK(with_if(HTTP_PROPPATCH, "/dav/locks/file.txt", "") == 423);
    CHECK(with_if(HTTP_PUT, "/dav/locks/file.txt", "(<opaquelocktoken:stale>)") == 412);
    CHECK(with_if(HTTP_PUT, "/dav/locks/file.txt", "(") == 400);
    CHECK(slurp(dir + "/locks/file.txt") == "old");

    CHECK(with_if(HTTP_PUT, "/dav/locks/file.txt", "(<" + token + ">)") == 200);
    CHECK(slurp(dir + "/locks/file.txt") == "new");
    // Only the destination is named
    CHECK(with_if(HTTP_MOVE, "/dav/fnconfig.ini", "</dav/locks/file.txt> (<" + token + ">)",
                  "/dav/locks/file.txt") == 204);

    CHECK(with_if(HTTP_DELETE, "/dav/locks/file.txt", "(<" + token + ">)") == 204);
    CHECK(with_if(HTTP_PUT, "/dav/locks/file.txt", "") == 201);
}

TEST_CASE("A lock on a name with a hash holds for that file only")
{
    std::string dir = root();
    write_file(dir + "/pair#1", "one");
    write_file(dir + "/pair#2", "two");
    std::string token;
    REQUIRE(lock_file("/dav/pair%231", token) == 200);
    CHECK(with_if(HTTP_PUT, "/dav/pair%231", "") == 423);
    CHECK(with_if(HTTP_PUT, "/dav/pair%232", "") == 200);
    CHECK(with_if(HTTP_PUT, "/dav/pair%231", "</dav/pair%231> (<" + token + ">)") == 200);
}

TEST_CASE("A lock is refreshed, expires and is given back")
{
    std::string dir = root();
    std::filesystem::create_directories(dir + "/lease");
    std::string token, next;
    CHECK(lock_file("/dav/absent/new.txt", token) == 409);
    REQUIRE(lock_file("/dav/lease/new.txt", token) == 201);
    CHECK(exists(dir + "/lease/new.txt"));

    fake_time_us += 50 * 1000000LL;
    Exchange refresh;
    refresh.req_headers["if"] = "(<" + token + ">)";
    refresh.req_headers["timeout"] = "Second-60";
    CHECK(request(HTTP_LOCK, "/dav/lease/new.txt", refresh) == 200);
    CHECK(contains(refresh.resp_body, "Second-60"));
    fake_time_us += 50 * 1000000LL;
    CHECK(lock_file("/dav/lease/new.txt", next) == 423);
    fake_time_us += 10 * 1000000LL;
    REQUIRE(lock_file("/dav/lease/new.txt", next) == 200);
    CHECK(next != token);

    Exchange stale, unlock;
    stale.req_headers["lock-token"] = "<" + token + ">";
    CHECK(request(HTTP_UNLOCK, "/dav/lease/new.txt", stale) == 409);
    unlock.req_headers["lock-token"] = "<" + next + ">";
    CHECK(request(HTTP_UNLOCK, "/dav/lease/new.txt", unlock) == 204);
    CHECK(with_if(HTTP_PUT, "/dav/lease/new.txt", "") == 200);
}

TEST_CASE("PROPFIND shows a file's locks")
{
    std::string dir = root();
    write_file(dir + "/shown.txt", "text");
    std::string first, second;
    REQUIRE(lock_file("/dav/shown.txt", first, "shared") == 200);
    REQUIRE(lock_file("/dav/shown.txt", second, "shared") == 200);
    Exchange exchange;
    exchange.req_headers["depth"] = "0";
    CHECK(request(HTTP_PROPFIND, "/dav/shown.txt", exchange) == 207);
    CHECK(contains(exchange.resp_body, first));
    CHECK(contains(exchange.resp_body, second));
    CHECK(contains(exchange.resp_body, "<D:owner>me</D:owner>"));
    CHECK(contains(exchange.resp_body, "<D:lockroot><D:href>/dav/shown.txt</D:href>"));
}

// An upload that stops at its body until it is released
struct HeldUpload
{
    std::promise<void> reached, released;
    Exchange exchange;

    HeldUpload(const std::string &uri, const std::string &body)
    {
        exchange.sockfd = 4;
        exchange.req_body = body;
        exchange.on_body = [this] {
            reached.set_value();
            released.get_future().wait();
        };
        start_request(HTTP_PUT, uri, exchange);
        reached.get_future().wait();
    }

    int finish()
    {
        released.set_value();
        return finish_request(exchange);
    }
};

// True when the request is only answered once the upload is over
static bool waits_for(HeldUpload &upload, http_method method, const std::string &uri,
                      Exchange &exchange)
{
    auto answer = std::async(std::launch::async, [&] { return request(method, uri, exchange); });
    bool waited = answer.wait_for(std::chrono::milliseconds(200)) == std::future_status::timeout;
    int uploaded = upload.finish();
    CHECK((uploaded == 200 || uploaded == 201));
    answer.wait();
    return waited;
}

static const std::string LOCK_BODY =
    "<lockinfo xmlns=\"DAV:\"><lockscope><exclusive/></lockscope>"
    "<locktype><write/></locktype></lockinfo>";

TEST_CASE("Other requests are answered while a big upload runs")
{
    std::string dir = root();
    std::string body = random_bytes(100000);
    HeldUpload upload("/dav/big.bin", body);
    CHECK(upload.exchange.background);

    Exchange listing;
    listing.req_headers["depth"] = "1";
    CHECK(request(HTTP_PROPFIND, "/dav/", listing) == 207);
    Exchange lock;
    lock.req_headers["depth"] = "0";
    lock.req_body = LOCK_BODY;
    CHECK(request(HTTP_LOCK, "/dav/big.bin", lock) == 200);
    Exchange unlock;
    unlock.req_headers["lock-token"] = lock.resp_headers["lock-token"];
    CHECK(request(HTTP_UNLOCK, "/dav/big.bin", unlock) == 204);

    // Only one runs in the background
    Exchange second;
    second.req_body = body;
    CHECK(request(HTTP_PUT, "/dav/second.bin", second) == 201);
    CHECK_FALSE(second.background);

    CHECK(upload.finish() == 201);
    CHECK_FALSE(upload.exchange.closed);
    CHECK(same(slurp(dir + "/big.bin"), body));
    CHECK(same(slurp(dir + "/second.bin"), body));
}

TEST_CASE("A request that needs the file of a running upload waits for it")
{
    std::string dir = root();
    std::string body = random_bytes(100000);
    {
        HeldUpload upload("/dav/busy.bin", body);
        Exchange exchange;
        CHECK(waits_for(upload, HTTP_GET, "/dav/busy.bin", exchange));
        CHECK(same(exchange.resp_body, body));
    }
    {
        HeldUpload upload("/dav/busy.bin", body);
        Exchange exchange;
        exchange.req_headers["destination"] = "/dav/moved.bin";
        CHECK(waits_for(upload, HTTP_MOVE, "/dav/busy.bin", exchange));
        CHECK(same(slurp(dir + "/moved.bin"), body));
    }
    {
        HeldUpload upload("/dav/busy.bin", body);
        Exchange exchange;
        CHECK(waits_for(upload, HTTP_DELETE, "/dav/BUSY.bin", exchange));
    }
    {
        write_file(dir + "/other.bin", "1");
        HeldUpload upload("/dav/busy.bin", body);
        Exchange exchange;
        CHECK_FALSE(waits_for(upload, HTTP_DELETE, "/dav/other.bin", exchange));
        CHECK_FALSE(exists(dir + "/other.bin"));
    }
}

TEST_CASE("A big download runs in the background, unless memory is short")
{
    std::string dir = root();
    std::string body = random_bytes(100000);
    write_file(dir + "/film.bin", body);
    for (size_t free : {100000, 15000})
    {
        heap_free = free;
        Exchange exchange;
        CHECK(request(HTTP_GET, "/dav/film.bin", exchange) == 200);
        CHECK(exchange.background == (free == 100000));
        CHECK_FALSE(exchange.closed);
        CHECK(same(exchange.resp_body, body));
    }
    heap_free = 100000;
}

TEST_CASE("A transfer takes the largest buffer that internal memory has room for")
{
    std::string dir = root();
    std::string body = random_bytes(100000);
    struct { size_t free, buffer; } cases[] = {
        {16384, 8192}, {16383, 4096}, {12288, 4096}, {12287, 0}};
    for (auto [free, buffer] : cases)
    {
        CAPTURE(free);
        heap_free = free;
        for (http_method method : {HTTP_PUT, HTTP_GET, HTTP_COPY})
        {
            CAPTURE(method);
            heap_last_malloc = 0;
            Exchange exchange;
            if (method == HTTP_PUT)
                exchange.req_body = body;
            exchange.req_headers["destination"] = "/dav/buffer-copy.bin";
            CHECK(request(method, "/dav/buffer.bin", exchange) < 300);
            CHECK(heap_last_malloc == buffer);
            if (method == HTTP_GET)
                CHECK(same(exchange.resp_body, body));
        }
        CHECK(same(slurp(dir + "/buffer.bin"), body));
        CHECK(same(slurp(dir + "/buffer-copy.bin"), body));
    }
    heap_free = 100000;
}

TEST_CASE("Big uploads sent one after another all run in the background")
{
    root();
    for (int count = 0; count < 3; count++)
    {
        Exchange exchange;
        exchange.req_body = random_bytes(100000);
        request(HTTP_PUT, "/dav/again.bin", exchange);
        CHECK(exchange.background);
    }
}

TEST_CASE("The rest of a refused upload is not left for the next request")
{
    root();
    Exchange exchange;
    exchange.req_body = random_bytes(100000);
    exchange.req_headers["depth"] = "wrong";
    CHECK(request(HTTP_PUT, "/dav/refused.bin", exchange) == 400);
    CHECK(exchange.background);
    CHECK_FALSE(exchange.closed);
    CHECK(exchange.req_pos == exchange.req_body.size());
}

TEST_CASE("Stopping the server ends a running upload and leaves no file")
{
    std::string dir = root();
    HeldUpload upload("/dav/stopped.bin", random_bytes(100000));
    auto stopped = std::async(std::launch::async, [] { server->transfers.stop(); });
    CHECK(stopped.wait_for(std::chrono::milliseconds(200)) == std::future_status::timeout);
    upload.finish();
    stopped.wait();
    CHECK(upload.exchange.closed);
    CHECK_FALSE(exists(dir + "/stopped.bin"));

    Exchange late;
    late.req_body = random_bytes(100000);
    CHECK(request(HTTP_PUT, "/dav/late.bin", late) == 201);
    CHECK_FALSE(late.background);
}
