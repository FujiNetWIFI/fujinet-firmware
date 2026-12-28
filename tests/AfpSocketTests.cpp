#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <cerrno>

extern "C" {
#include "afp_socket.h"
}

#ifndef _WIN32
#include <sys/socket.h>
#include <unistd.h>
#endif

// The library decides what went wrong from errno, on every platform.
TEST_CASE("a failed read reports why through errno")
{
    char buf[4];
    errno = 0;
    CHECK(afp_sock_read(-1, buf, sizeof(buf)) < 0);
    CHECK(errno != 0);
}

TEST_CASE("a failed write reports why through errno")
{
    errno = 0;
    CHECK(afp_sock_write(-1, "x", 1) < 0);
    CHECK(errno != 0);
}

#ifndef _WIN32
TEST_CASE("writing after the server hung up fails with EPIPE instead of killing the process")
{
    int sv[2];
    REQUIRE(socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == 0);
    afp_sock_prepare(sv[0]);
    close(sv[1]);

    errno = 0;
    CHECK(afp_sock_write(sv[0], "x", 1) < 0);
    CHECK(errno == EPIPE);
    afp_sock_close(sv[0]);
}
#else
TEST_CASE("Winsock sockets carry data through the wrappers and report errors through errno")
{
    WSADATA wsa;
    REQUIRE(WSAStartup(MAKEWORD(2, 2), &wsa) == 0);

    sockaddr_in addr = {};
    int len = sizeof(addr);
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    SOCKET listener = socket(AF_INET, SOCK_STREAM, 0);
    REQUIRE(bind(listener, (sockaddr *)&addr, len) == 0);
    REQUIRE(listen(listener, 1) == 0);
    REQUIRE(getsockname(listener, (sockaddr *)&addr, &len) == 0);
    int client = (int)socket(AF_INET, SOCK_STREAM, 0);
    REQUIRE(connect(client, (sockaddr *)&addr, len) == 0);
    int server = (int)accept(listener, nullptr, nullptr);

    char buf[4] = {};
    CHECK(afp_sock_write(client, "abc", 3) == 3);
    CHECK(afp_sock_read(server, buf, sizeof(buf)) == 3);
    CHECK(buf[2] == 'c');

    afp_sock_close(server);
    CHECK(afp_sock_read(client, buf, sizeof(buf)) == 0);

    shutdown(client, SD_SEND);
    errno = 0;
    CHECK(afp_sock_write(client, "x", 1) < 0);
    CHECK(errno == EPIPE);

    afp_sock_close(client);
    errno = 0;
    CHECK(afp_sock_read(client, buf, sizeof(buf)) < 0);
    CHECK(errno == EBADF);

    closesocket(listener);
    WSACleanup();
}
#endif
