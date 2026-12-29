#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <cerrno>
#include <cstdint>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

extern "C" {
#include "afp_socket.h"

int helper_start(void);
int helper_login_error(const char *host, int port);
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

static const int loop_error = helper_start();

static constexpr uint8_t DSI_CLOSE_SESSION = 1;
static constexpr uint8_t DSI_COMMAND = 2;
static constexpr uint8_t DSI_GET_STATUS = 3;

static constexpr int32_t BAD_UAM = -5002;
static constexpr int32_t MISC_ERROR = -5014;
static constexpr int32_t NO_SERVER = -5016;
static constexpr int32_t PARAMETER_ERROR = -5019;
static constexpr int32_t USER_NOT_AUTHENTICATED = -5023;
static constexpr int32_t SERVER_GOING_DOWN = -5027;
static constexpr int32_t PASSWORD_EXPIRED = -5042;

struct FakeServer
{
    int32_t status_result = 0;
    int32_t login_result = 0;
    std::string version = "AFP3.1";
    std::string login_method = "No User Authent";
};

static int listen_on_loopback(int &port)
{
    int sock = static_cast<int>(socket(AF_INET, SOCK_STREAM, 0));
    REQUIRE(sock >= 0);
    sockaddr_in address = {};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    REQUIRE(bind(sock, reinterpret_cast<sockaddr *>(&address), sizeof(address)) == 0);
    REQUIRE(listen(sock, 8) == 0);
    socklen_t length = sizeof(address);
    REQUIRE(getsockname(sock, reinterpret_cast<sockaddr *>(&address), &length) == 0);
    port = ntohs(address.sin_port);
    return sock;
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

static void add_pascal(std::vector<uint8_t> &data, const std::string &text)
{
    data.push_back(static_cast<uint8_t>(text.size()));
    data.insert(data.end(), text.begin(), text.end());
}

// What a server says about itself, with the offset of each part in front.
static std::vector<uint8_t> status_body(const FakeServer &server)
{
    std::vector<uint8_t> data(10);
    add_pascal(data, "A");
    data.resize(20);
    data[1] = static_cast<uint8_t>(data.size());
    add_pascal(data, "Fake");
    data[3] = static_cast<uint8_t>(data.size());
    data.push_back(1);
    add_pascal(data, server.version);
    data[5] = static_cast<uint8_t>(data.size());
    data.push_back(1);
    add_pascal(data, server.login_method);
    data[13] = static_cast<uint8_t>(data.size());
    data.resize(data.size() + 16);
    return data;
}

static void answer_connection(int sock, const FakeServer &server)
{
    uint8_t request[16];
    while (read_up_to(sock, request, sizeof(request)) == sizeof(request) &&
           request[1] != DSI_CLOSE_SESSION)
    {
        // No request in a login is longer than 255 bytes.
        std::vector<uint8_t> body(request[11]);
        if (read_up_to(sock, body.data(), body.size()) != body.size()) break;

        std::vector<uint8_t> reply = {1, request[1], request[2], request[3]};
        reply.resize(16);
        uint32_t result = 0;
        if (request[1] == DSI_GET_STATUS) result = static_cast<uint32_t>(server.status_result);
        if (request[1] == DSI_COMMAND) result = static_cast<uint32_t>(server.login_result);
        for (size_t idx = 0; idx < 4; idx++)
            reply[4 + idx] = static_cast<uint8_t>(result >> (24 - 8 * idx));
        if (request[1] == DSI_GET_STATUS && result == 0)
        {
            std::vector<uint8_t> status = status_body(server);
            reply[11] = static_cast<uint8_t>(status.size());
            reply.insert(reply.end(), status.begin(), status.end());
        }
        if (afp_sock_write(sock, reply.data(), reply.size()) < 0) break;
    }
}

static int login_error(const FakeServer &server)
{
    int port = 0;
    int listener = listen_on_loopback(port);
    std::thread responder([&] {
        // The library asks for the status on one connection and logs in on the next.
        const int connections = (server.status_result == 0) ? 2 : 1;
        for (int count = 0; count < connections; count++)
        {
            int sock = static_cast<int>(accept(listener, nullptr, nullptr));
            if (sock < 0) return;
            answer_connection(sock, server);
            afp_sock_close(sock);
        }
    });
    int error = helper_login_error("127.0.0.1", port);
    responder.join();
    afp_sock_close(listener);
    return error;
}

static int refused_login_error(int32_t result)
{
    FakeServer server;
    server.login_result = result;
    return login_error(server);
}

TEST_CASE("a name that does not resolve is an unreachable host")
{
    REQUIRE(loop_error == 0);
    CHECK(helper_login_error("no-such-host.invalid", 548) == EHOSTUNREACH);
}

TEST_CASE("a port nothing listens on is a refused connection")
{
    int port = 0;
    afp_sock_close(listen_on_loopback(port));
    CHECK(helper_login_error("127.0.0.1", port) == ECONNREFUSED);
}

TEST_CASE("a server that does not give its status is not a refused login")
{
    FakeServer server;
    server.status_result = MISC_ERROR;
    CHECK(login_error(server) == EIO);
}

TEST_CASE("a refused user or password is a denied access")
{
    CHECK(refused_login_error(USER_NOT_AUTHENTICATED) == EACCES);
    CHECK(refused_login_error(PARAMETER_ERROR) == EACCES);
    CHECK(refused_login_error(PASSWORD_EXPIRED) == EACCES);
}

TEST_CASE("a server that takes no logins now is a refused connection")
{
    CHECK(refused_login_error(NO_SERVER) == ECONNREFUSED);
    CHECK(refused_login_error(SERVER_GOING_DOWN) == ECONNREFUSED);
}

TEST_CASE("a server with no version or login method in common is an unsupported protocol")
{
    CHECK(refused_login_error(BAD_UAM) == EPROTONOSUPPORT);

    FakeServer other_version;
    other_version.version = "AFP9.9";
    CHECK(login_error(other_version) == EPROTONOSUPPORT);

    FakeServer other_method;
    other_method.login_method = "Client Krb v2";
    CHECK(login_error(other_method) == EPROTONOSUPPORT);
}
