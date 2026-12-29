#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <atomic>
#include <cerrno>
#include <cstdint>
#include <cstring>
#include <thread>
#include <vector>

extern "C" {
#include "afp_socket.h"

int helper_mount(int port);
void helper_unmount(void);
int helper_creat(const char *path);
int helper_unlink(const char *path);
int helper_mkdir(const char *path);
int helper_rmdir(const char *path);
int helper_rename(const char *from, const char *dest);
int helper_utime(const char *path);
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

static constexpr uint8_t GET_FILE_DIR_PARMS = 34;
static constexpr int32_t OBJECT_NOT_FOUND = -5018;

static std::atomic<int> requests{0};
static std::atomic<bool> parent_is_a_file{false};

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

// Answers a lookup with "not found" or with a file, and all else with "not found".
static void answer_requests(int listener)
{
    int sock = static_cast<int>(accept(listener, nullptr, nullptr));
    uint8_t request[16];
    while (sock >= 0 && read_up_to(sock, request, sizeof(request)) == sizeof(request))
    {
        uint32_t length = (uint32_t(request[8]) << 24) | (uint32_t(request[9]) << 16) |
                          (uint32_t(request[10]) << 8) | request[11];
        std::vector<uint8_t> body(length);
        if (read_up_to(sock, body.data(), length) != length) break;
        requests++;

        // DSI header, then file bitmap (node ID), folder bitmap, "is a file", node ID.
        uint8_t reply[26] = {1, request[1], request[2], request[3]};
        size_t reply_size = 16;
        if (parent_is_a_file && length && body[0] == GET_FILE_DIR_PARMS)
        {
            reply[11] = 10;
            reply[16] = 0x01;
            reply[25] = 99;
            reply_size = sizeof(reply);
        }
        else
        {
            const uint32_t error = htonl(static_cast<uint32_t>(OBJECT_NOT_FOUND));
            std::memcpy(reply + 4, &error, sizeof(error));
        }
        afp_sock_write(sock, reply, reply_size);
    }
    if (sock >= 0) afp_sock_close(sock);
}

// Looking for the parent takes one request. A second one would act on another folder.
template <typename Call> static void refused_after_one_lookup(Call call)
{
    const int before = requests;
    CHECK(call() == -ENOENT);
    CHECK(requests - before == 1);
}

static void try_every_operation()
{
    refused_after_one_lookup([] { return helper_creat("/parent/name"); });
    refused_after_one_lookup([] { return helper_unlink("/parent/name"); });
    refused_after_one_lookup([] { return helper_mkdir("/parent/name"); });
    refused_after_one_lookup([] { return helper_rmdir("/parent/name"); });
    refused_after_one_lookup([] { return helper_utime("/parent/name"); });
    refused_after_one_lookup([] { return helper_rename("/parent/name", "/other"); });
    refused_after_one_lookup([] { return helper_rename("/other", "/parent/name"); });
}

TEST_CASE("an operation below a missing parent is refused")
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
    std::thread responder(answer_requests, listener);

    // A joinable thread must not outlive a failed check.
    const int mount_result = helper_mount(ntohs(address.sin_port));
    CHECK(mount_result == 0);
    if (mount_result == 0)
    {
        try_every_operation();
        parent_is_a_file = true;
        try_every_operation();
        helper_unmount();
    }
    else
    {
        afp_sock_close(listener);
    }
    responder.join();
    if (mount_result == 0) afp_sock_close(listener);
}
