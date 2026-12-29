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

int helper_mount(int port, unsigned int quantum, int locking);
void helper_unmount(void);
int helper_write(const char *data, unsigned int size);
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

static constexpr uint8_t BYTE_RANGE_LOCK_EXT = 59;
static constexpr uint8_t WRITE_EXT = 61;

static constexpr int32_t ACCEPTED = 0;
static constexpr int32_t ACCESS_DENIED = -5000;
static constexpr int32_t DISK_FULL = -5008;
static constexpr int32_t FILE_BUSY = -5010;
static constexpr int32_t RANGE_NOT_LOCKED = -5020;

struct Answers
{
    int32_t write = ACCEPTED;
    int first_refused_write = 1;
    int32_t lock = ACCEPTED;
    int32_t unlock = ACCEPTED;
};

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

enum class Locking
{
    OFF,
    ON
};

// A server on a loopback socket, with a volume of it mounted while this lives.
class WriteServer
{
public:
    WriteServer(const Answers &answers, unsigned int quantum, Locking locking) : _answers(answers)
    {
        _listener = static_cast<int>(socket(AF_INET, SOCK_STREAM, 0));
        REQUIRE(_listener >= 0);
        sockaddr_in address;
        std::memset(&address, 0, sizeof(address));
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        socklen_t size = sizeof(address);
        REQUIRE(bind(_listener, reinterpret_cast<sockaddr *>(&address), sizeof(address)) == 0);
        REQUIRE(listen(_listener, 1) == 0);
        REQUIRE(getsockname(_listener, reinterpret_cast<sockaddr *>(&address), &size) == 0);
        // The connect completes from the backlog, before anything accepts it.
        REQUIRE(helper_mount(ntohs(address.sin_port), quantum, locking == Locking::ON) == 0);
        _responder = std::thread([this] { answer_requests(); });
    }

    ~WriteServer()
    {
        helper_unmount();
        _responder.join();
        afp_sock_close(_listener);
    }

    int writes() const { return _writes; }
    int unlocks() const { return _unlocks; }

private:
    int32_t result_for(const std::vector<uint8_t> &body)
    {
        if (body.size() < 2) return ACCEPTED;
        if (body[0] == WRITE_EXT)
            return ++_writes >= _answers.first_refused_write ? _answers.write : ACCEPTED;
        if (body[0] != BYTE_RANGE_LOCK_EXT) return ACCEPTED;
        if ((body[1] & 1) == 0) return _answers.lock;
        _unlocks++;
        return _answers.unlock;
    }

    void answer_requests()
    {
        int sock = static_cast<int>(accept(_listener, nullptr, nullptr));
        uint8_t request[16];
        while (sock >= 0 && read_up_to(sock, request, sizeof(request)) == sizeof(request))
        {
            uint32_t length = (uint32_t(request[8]) << 24) | (uint32_t(request[9]) << 16) |
                              (uint32_t(request[10]) << 8) | request[11];
            std::vector<uint8_t> body(length);
            if (read_up_to(sock, body.data(), length) != length) break;

            // DSI header, then the 64-bit offset that a lock or write returns.
            const int32_t result = result_for(body);
            const uint32_t code = htonl(static_cast<uint32_t>(result));
            uint8_t reply[24] = {1, request[1], request[2], request[3]};
            std::memcpy(reply + 4, &code, sizeof(code));
            if (result == ACCEPTED) reply[11] = 8;
            afp_sock_write(sock, reply, result == ACCEPTED ? 24 : 16);
        }
        if (sock >= 0) afp_sock_close(sock);
    }

    const Answers _answers;
    int _listener = -1;
    std::atomic<int> _writes{0};
    std::atomic<int> _unlocks{0};
    std::thread _responder;
};

static constexpr char DATA[] = "0123456789";
static constexpr unsigned int DATA_SIZE = sizeof(DATA) - 1;
static constexpr unsigned int LARGE_QUANTUM = 1024;

TEST_CASE("an accepted write returns its length")
{
    for (Locking locking : {Locking::OFF, Locking::ON})
    {
        WriteServer server({}, LARGE_QUANTUM, locking);
        CHECK(helper_write(DATA, DATA_SIZE) == DATA_SIZE);
        CHECK(server.writes() == 1);
        CHECK(server.unlocks() == (locking == Locking::ON ? 1 : 0));
    }
}

TEST_CASE("a refused write is reported and its range unlocked")
{
    const struct
    {
        int32_t answer;
        int expected;
    } cases[] = {
        {ACCESS_DENIED, -EACCES},
        {DISK_FULL, -ENOSPC},
        {FILE_BUSY, -EIO}, // Has no errno of its own in the library.
    };
    for (const auto &refusal : cases)
    {
        Answers answers;
        answers.write = refusal.answer;
        WriteServer server(answers, LARGE_QUANTUM, Locking::ON);
        CHECK(helper_write(DATA, DATA_SIZE) == refusal.expected);
        CHECK(server.unlocks() == 1);
    }
}

TEST_CASE("a write refused part way returns what was written")
{
    Answers answers;
    answers.write = DISK_FULL;
    answers.first_refused_write = 2;
    WriteServer server(answers, 4, Locking::OFF);
    CHECK(helper_write(DATA, DATA_SIZE) == 4);
    CHECK(server.writes() == 2);
}

TEST_CASE("nothing is written when the range cannot be locked")
{
    Answers answers;
    answers.lock = ACCESS_DENIED;
    WriteServer server(answers, LARGE_QUANTUM, Locking::ON);
    CHECK(helper_write(DATA, DATA_SIZE) == -EBUSY);
    CHECK(server.writes() == 0);
}

TEST_CASE("written data counts when the range does not unlock")
{
    Answers answers;
    answers.unlock = RANGE_NOT_LOCKED;
    WriteServer server(answers, LARGE_QUANTUM, Locking::ON);
    CHECK(helper_write(DATA, DATA_SIZE) == DATA_SIZE);
}
