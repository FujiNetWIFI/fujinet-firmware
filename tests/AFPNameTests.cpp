#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <cstdint>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

extern "C" {
#include "afp_protocol.h"
#include "afp_socket.h"
#include "codepage.h"

int helper_first_name(int port, int encoding, char *name, size_t name_len);
}

#ifdef _WIN32
#include <ws2tcpip.h>

// Not cleaned up: the event loop uses Winsock until the process ends.
static const int winsock_started = [] {
    WSADATA wsa;
    return WSAStartup(MAKEWORD(2, 2), &wsa);
}();
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#endif

static constexpr char REFUSED[] = "<refused>";

static std::string to_server(char encoding, std::string path)
{
    char out[AFP_MAX_PATH];
    if (convert_path_to_afp(encoding, out, &path[0], sizeof(out)) != 0) return REFUSED;
    return out;
}

static std::string from_server(char encoding, std::string name)
{
    char out[AFP_MAX_PATH];
    if (convert_path_to_unix(encoding, out, &name[0], sizeof(out)) != 0) return REFUSED;
    return out;
}

TEST_CASE("long names travel as MacRoman")
{
    CHECK(to_server(kFPLongName, "/Caf\xc3\xa9/Read Me") == "/Caf\x8e/Read Me");
    CHECK(from_server(kFPLongName, "Caf\x8e") == "Caf\xc3\xa9");
    CHECK(from_server(kFPLongName, "Andr\x8e\xd5s Mac") == "Andr\xc3\xa9\xe2\x80\x99s Mac");
}

TEST_CASE("a path MacRoman cannot hold is refused")
{
    CHECK(to_server(kFPLongName, "/\xe6\x97\xa5.txt") == REFUSED);
}

TEST_CASE("UTF-8 names are decomposed on the server and composed here")
{
    CHECK(to_server(kFPUTF8Name, "/\xc3\xa4.txt") == "/a\xcc\x88.txt");
    CHECK(from_server(kFPUTF8Name, "a\xcc\x88.txt") == "\xc3\xa4.txt");
    // e, circumflex and acute become one character.
    CHECK(from_server(kFPUTF8Name, "Vie\xcc\x82\xcc\x81t") == "Vi\xe1\xba\xbft");
}

TEST_CASE("a UTF-8 name that cannot be composed is unchanged")
{
    for (const char *name : {"", "plain", "\xf0\x9f\x92\xbe disk", "q\xcc\x88", "bad\xff!",
                             "cut\xc3", "cut\xe2\x82", "\xc0\xaf", "\xed\xa0\x80"})
    {
        CAPTURE(name);
        CHECK(from_server(kFPUTF8Name, name) == name);
    }
}

TEST_CASE("a mark does not combine across bytes that are not UTF-8")
{
    CHECK(from_server(kFPUTF8Name, "a\xff\xcc\x88") == "a\xff\xcc\x88");
}

TEST_CASE("a long UTF-8 name fits, and one that does not is refused")
{
    const std::string longest(AFP_MAX_PATH - 1, 'x');
    CHECK(from_server(kFPUTF8Name, longest) == longest);
    CHECK(from_server(kFPUTF8Name, longest + "x") == REFUSED);
}

TEST_CASE("a refused UTF-8 name ends between two characters")
{
    char out[5];
    CHECK(convert_utf8dec_to_utf8pre("ab\xe2\x82\xac", 5, out, sizeof(out)) == -1);
    CHECK(std::string(out) == "ab");
}

// Returns less than len when the connection ends.
static size_t read_up_to(int sock, uint8_t *buf, size_t len)
{
    size_t got = 0;
    while (got < len)
    {
        auto count = afp_sock_read(sock, buf + got, len - got);
        if (count <= 0) break;
        got += static_cast<size_t>(count);
    }
    return got;
}

// A folder holding one file, listed once.
static void serve_listing(int listener, const std::string &name)
{
    int sock = static_cast<int>(accept(listener, nullptr, nullptr));
    REQUIRE(sock >= 0);
    int asked = 0;
    uint8_t request[16];
    while (read_up_to(sock, request, sizeof(request)) == sizeof(request))
    {
        std::vector<uint8_t> body((request[10] << 8) | request[11]);
        if (read_up_to(sock, body.data(), body.size()) != body.size()) break;

        std::vector<uint8_t> payload;
        uint32_t code = htonl(static_cast<uint32_t>(kFPObjectNotFound));
        if (asked++ == 0)
        {
            code = 0;
            // Bitmaps for files and folders, count, entry length, file, then
            // the offset of the name.
            payload = {0, kFPLongNameBit, 0, kFPLongNameBit, 0, 1,
                       static_cast<uint8_t>(name.size() + 5), 0, 0, 2,
                       static_cast<uint8_t>(name.size())};
            payload.insert(payload.end(), name.begin(), name.end());
        }
        std::vector<uint8_t> reply(16, 0);
        reply[0] = 1;
        std::memcpy(&reply[1], request + 1, 3);
        std::memcpy(&reply[4], &code, sizeof(code));
        reply[11] = static_cast<uint8_t>(payload.size());
        reply.insert(reply.end(), payload.begin(), payload.end());
        afp_sock_write(sock, reply.data(), reply.size());
    }
    afp_sock_close(sock);
}

static std::string listed_name(int encoding, const std::string &name)
{
    int listener = static_cast<int>(socket(AF_INET, SOCK_STREAM, 0));
    REQUIRE(listener >= 0);
    sockaddr_in address;
    std::memset(&address, 0, sizeof(address));
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    socklen_t size = sizeof(address);
    REQUIRE(bind(listener, reinterpret_cast<sockaddr *>(&address), sizeof(address)) == 0);
    REQUIRE(listen(listener, 1) == 0);
    REQUIRE(getsockname(listener, reinterpret_cast<sockaddr *>(&address), &size) == 0);

    std::thread server(serve_listing, listener, name);
    char listed[AFP_MAX_PATH] = "";
    int result = helper_first_name(ntohs(address.sin_port), encoding, listed, sizeof(listed));
    server.join();
    afp_sock_close(listener);
    CHECK(result == 0);
    return listed;
}

TEST_CASE("a folder lists its names converted")
{
    CHECK(listed_name(kFPLongName, "Caf\x8e") == "Caf\xc3\xa9");
    CHECK(listed_name(kFPUTF8Name, "a\xcc\x88.txt") == "\xc3\xa4.txt");
}

TEST_CASE("a name that cannot be converted is listed as the server sent it")
{
    CHECK(listed_name(kFPUTF8Name, "\xf0\x9f\x92\xbe disk") == "\xf0\x9f\x92\xbe disk");
}
