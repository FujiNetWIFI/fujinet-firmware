#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>
#include <initializer_list>

#include "HTTP.h"
#include "samlib.h"
#include "fnTcpClient.h"

FakeHttpServer fake_http;

// TCP.cpp is linked only because Protocol.cpp casts to it; its harness wants this.
FakePeer fake_peer;

// utils.cpp's speech helper is never called here; the stub keeps SAM out of the link.
int sam(int argc, char **argv) { return 0; }

namespace
{

struct Channel
{
    std::string rx, tx, sp;
    NetworkProtocolHTTP http{&rx, &tx, &sp};
    PeoplesUrlParser url{"HTTP://host/path"};

    explicit Channel(HTTP_METHOD method)
    {
        fake_http = FakeHttpServer();
        auto mode = static_cast<fileAccessMode_t>(static_cast<uint8_t>(method));
        REQUIRE(http.open(&url, mode, NETPROTO_TRANS::NONE) == FUJI_ERROR::NONE);
    }

    void write(const std::string &data)
    {
        tx = data;
        REQUIRE(http.write(data.size()) == FUJI_ERROR::NONE);
    }

    void post_data(const std::string &data)
    {
        REQUIRE(http.set_channel_mode(HTTP_CHANMODE::SET_POST_DATA) == FUJI_ERROR::NONE);
        write(data);
        REQUIRE(http.set_channel_mode(HTTP_CHANMODE::BODY) == FUJI_ERROR::NONE);
    }

    void collect_headers(std::initializer_list<const char *> names)
    {
        REQUIRE(http.set_channel_mode(HTTP_CHANMODE::COLLECT_HEADERS) == FUJI_ERROR::NONE);
        for (const char *name : names)
            write(name);
        REQUIRE(http.set_channel_mode(HTTP_CHANMODE::BODY) == FUJI_ERROR::NONE);
        status();
        REQUIRE(http.set_channel_mode(HTTP_CHANMODE::GET_HEADERS) == FUJI_ERROR::NONE);
    }

    std::string read_header()
    {
        NetworkProtocol &channel = http;
        const size_t length = channel.available();
        REQUIRE(length > 0);
        REQUIRE(channel.read(length) == FUJI_ERROR::NONE);
        std::string value = rx.substr(0, length);
        rx.erase(0, value.size());
        return value;
    }

    void status()
    {
        NetworkStatus st;
        http.status(&st);
    }
};

} // namespace

// fujinet-lib's network_http_put(): body in SET_POST_DATA, then BODY.
TEST_CASE("a PUT whose body is sent as post data goes out on the first STATUS, once")
{
    Channel ch(HTTP_METHOD::PUT);
    ch.post_data("body");
    ch.status();

    REQUIRE(fake_http.requests.size() == 1);
    CHECK(fake_http.requests[0].method == "PUT");
    CHECK(fake_http.requests[0].body == "body");

    ch.http.close();
    CHECK(fake_http.requests.size() == 1);
}

TEST_CASE("a PUT with nothing before the close goes out at the close")
{
    Channel ch(HTTP_METHOD::PUT);
    ch.post_data("body");
    ch.http.close();

    REQUIRE(fake_http.requests.size() == 1);
    CHECK(fake_http.requests[0].method == "PUT");
    CHECK(fake_http.requests[0].body == "body");
}

// The body written in BODY mode, with a STATUS between writes.
TEST_CASE("a PUT body written in BODY mode goes out whole, at the close")
{
    Channel ch(HTTP_METHOD::PUT);
    ch.write("part1,");
    ch.status();
    ch.write("part2");
    ch.status();
    CHECK(fake_http.requests.empty());

    ch.http.close();
    REQUIRE(fake_http.requests.size() == 1);
    CHECK(fake_http.requests[0].method == "PUT");
    CHECK(fake_http.requests[0].body == "part1,part2");
}

TEST_CASE("a read after a BODY-mode PUT body sends it, and the close does not resend it")
{
    Channel ch(HTTP_METHOD::PUT);
    fake_http.response = "ok";
    ch.write("body");
    ch.http.read(2);

    REQUIRE(fake_http.requests.size() == 1);
    CHECK(fake_http.requests[0].body == "body");

    ch.http.close();
    CHECK(fake_http.requests.size() == 1);
}

TEST_CASE("OPEN_MODE_HTTP_PUT_H sends a PUT with the headers that were set, once")
{
    Channel ch(HTTP_METHOD::PUT_H);
    REQUIRE(ch.http.set_channel_mode(HTTP_CHANMODE::SET_HEADERS) == FUJI_ERROR::NONE);
    ch.write("Content-Type: application/json");
    ch.post_data("{}");
    ch.status();

    REQUIRE(fake_http.requests.size() == 1);
    CHECK(fake_http.requests[0].method == "PUT");
    CHECK(fake_http.requests[0].body == "{}");
    CHECK(fake_http.requests[0].headers["Content-Type"] == "application/json");

    ch.http.close();
    CHECK(fake_http.requests.size() == 1);
}

TEST_CASE("a header set with no space after the colon keeps its whole value")
{
    Channel ch(HTTP_METHOD::PUT_H);
    REQUIRE(ch.http.set_channel_mode(HTTP_CHANMODE::SET_HEADERS) == FUJI_ERROR::NONE);
    ch.write("Content-Type:application/json");
    ch.post_data("{}");
    ch.status();

    REQUIRE(fake_http.requests.size() == 1);
    CHECK(fake_http.requests[0].headers["Content-Type"] == "application/json");
}

TEST_CASE("a header set with an empty value is sent empty")
{
    Channel ch(HTTP_METHOD::PUT_H);
    REQUIRE(ch.http.set_channel_mode(HTTP_CHANMODE::SET_HEADERS) == FUJI_ERROR::NONE);
    ch.write("X-Empty:");
    ch.post_data("{}");
    ch.status();

    REQUIRE(fake_http.requests.size() == 1);
    REQUIRE(fake_http.requests[0].headers.count("X-Empty") == 1);
    CHECK(fake_http.requests[0].headers["X-Empty"].empty());
}

TEST_CASE("a returned header value ends in the computer's native line ending")
{
    for (const char *eol : {"\x9b", "\r", "\r\n"})
    {
        Channel chan(HTTP_METHOD::GET_H);
        chan.http.native_eol = eol;
        fake_http.response_headers["Server"] = "nginx";
        chan.collect_headers({"Server"});

        CHECK(chan.read_header() == std::string("nginx") + eol);
    }
}

TEST_CASE("LF translation preserves CRLF between consecutive header values")
{
    Channel chan(HTTP_METHOD::GET_H);
    chan.http.native_eol = "\r\n";
    chan.http.translation_mode = NETPROTO_TRANS::LF;
    fake_http.response_headers = {{"A", "one"}, {"B", "two"}};
    chan.collect_headers({"A", "B"});

    CHECK(chan.read_header() == "one\r\n");
    CHECK(chan.read_header() == "two\r\n");
    CHECK(chan.http.translation_mode == NETPROTO_TRANS::LF);
}

TEST_CASE("a header read before any STATUS is translated too")
{
    Channel chan(HTTP_METHOD::GET_H);
    chan.http.native_eol = "\r";
    chan.http.translation_mode = NETPROTO_TRANS::LF;
    fake_http.response_headers["X-Lines"] = "one\ntwo";
    REQUIRE(chan.http.set_channel_mode(HTTP_CHANMODE::COLLECT_HEADERS) == FUJI_ERROR::NONE);
    chan.write("X-Lines");
    REQUIRE(chan.http.set_channel_mode(HTTP_CHANMODE::GET_HEADERS) == FUJI_ERROR::NONE);

    NetworkProtocol &channel = chan.http;
    REQUIRE(channel.read(8) == FUJI_ERROR::NONE);
    CHECK(chan.rx == "one\rtwo\r");
    CHECK(fake_http.requests.size() == 1);
}

TEST_CASE("a read after the last header reports end of file")
{
    Channel chan(HTTP_METHOD::GET_H);
    fake_http.response_headers = {{"A", "one"}, {"B", "two"}};
    chan.collect_headers({"A", "B"});
    chan.read_header();
    chan.read_header();

    NetworkProtocol &channel = chan.http;
    CHECK(channel.available() == 0);
    CHECK(channel.read(8) != FUJI_ERROR::NONE);
    CHECK(chan.http.error == NDEV_STATUS::END_OF_FILE);
}

TEST_CASE("a header name collected twice still reaches end of file")
{
    Channel chan(HTTP_METHOD::GET_H);
    fake_http.response_headers["A"] = "one";
    chan.collect_headers({"A", "A"});
    chan.read_header();

    NetworkProtocol &channel = chan.http;
    CHECK(channel.available() == 0);
    NetworkStatus st;
    REQUIRE(chan.http.status(&st) == FUJI_ERROR::NONE);
    CHECK(st.error == NDEV_STATUS::END_OF_FILE);
}

TEST_CASE("a POST goes out on the first STATUS and not again at the close")
{
    Channel ch(HTTP_METHOD::POST);
    ch.post_data("body");
    ch.status();

    REQUIRE(fake_http.requests.size() == 1);
    CHECK(fake_http.requests[0].method == "POST");
    CHECK(fake_http.requests[0].body == "body");

    ch.http.close();
    CHECK(fake_http.requests.size() == 1);
}

namespace
{

const std::string LISTING =
    "<D:multistatus xmlns:D=\"DAV:\">"
    "<D:response><D:displayname>games</D:displayname></D:response>"
    "<D:response><D:displayname>Galaxions &amp; Munchman.atr</D:displayname>"
    "<D:getcontentlength>92176</D:getcontentlength></D:response>"
    "<D:response><D:displayname>plain.atr</D:displayname>"
    "<D:getcontentlength>16</D:getcontentlength></D:response>"
    "</D:multistatus>";

// The first <response> is the directory itself, which the parser leaves out.
void check_listing(const WebDAV &dav)
{
    REQUIRE(dav.entries.size() == 2);
    CHECK(dav.entries[0].filename == "Galaxions & Munchman.atr");
    CHECK(dav.entries[0].fileSize == "92176");
    CHECK(dav.entries[1].filename == "plain.atr");
    CHECK(dav.entries[1].fileSize == "16");
}

} // namespace

TEST_CASE("a WebDAV listing keeps the whole name of an entry with an ampersand")
{
    WebDAV dav;
    REQUIRE_FALSE(dav.begin_parser());
    REQUIRE_FALSE(dav.parse(LISTING.c_str(), LISTING.size(), true));
    dav.end_parser();
    check_listing(dav);
}

TEST_CASE("a WebDAV listing is the same wherever the response is split")
{
    for (size_t split = 1; split < LISTING.size(); ++split)
    {
        CAPTURE(split);
        const std::string head = LISTING.substr(0, split);
        const std::string tail = LISTING.substr(split);
        WebDAV dav;
        REQUIRE_FALSE(dav.begin_parser());
        REQUIRE_FALSE(dav.parse(head.c_str(), head.size(), false));
        REQUIRE_FALSE(dav.parse(tail.c_str(), tail.size(), true));
        dav.end_parser();
        check_listing(dav);
    }
}
