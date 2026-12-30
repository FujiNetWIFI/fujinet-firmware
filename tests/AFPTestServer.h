#ifndef AFP_TEST_SERVER_H
#define AFP_TEST_SERVER_H

#include <doctest/doctest.h>

#include <atomic>
#include <cstdint>
#include <functional>
#include <thread>
#include <utility>

#include "global_types.h"

extern "C" {
struct afp_server;
#include "afp_socket.h"
#include "dsi_protocol.h"
}

#ifdef _WIN32
#include <ws2tcpip.h>

// Not cleaned up: the library's event loop uses Winsock until the process ends.
inline const int winsock_started = [] {
    WSADATA wsa;
    return WSAStartup(MAKEWORD(2, 2), &wsa);
}();
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#endif

struct DSIHeader
{
    uint8_t is_reply;
    uint8_t command;
    u16be_t request_id;
    u32be_t result; // The data offset in a request.
    u32be_t length;
    u32be_t reserved;
} __attribute__((packed));
static_assert(sizeof(DSIHeader) == 16, "a DSI header is 16 bytes");

inline int listen_on_loopback(int &port)
{
    int listener = static_cast<int>(socket(AF_INET, SOCK_STREAM, 0));
    REQUIRE(listener >= 0);
    sockaddr_in address = {};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    socklen_t size = sizeof(address);
    REQUIRE(bind(listener, reinterpret_cast<sockaddr *>(&address), size) == 0);
    REQUIRE(listen(listener, 32) == 0);
    REQUIRE(getsockname(listener, reinterpret_cast<sockaddr *>(&address), &size) == 0);
    port = ntohs(address.sin_port);
    return listener;
}

inline success_is_true read_all(int sock, void *buffer, size_t length)
{
    auto *next = static_cast<uint8_t *>(buffer);
    while (length > 0)
    {
        auto count = afp_sock_read(sock, next, length);
        if (count <= 0) RETURN_ERROR_AS_FALSE();
        next += count;
        length -= static_cast<size_t>(count);
    }
    RETURN_SUCCESS_AS_TRUE();
}

template <typename Wire> ByteBuffer wire_bytes(const Wire &wire)
{
    const auto *first = reinterpret_cast<const uint8_t *>(&wire);
    return ByteBuffer(first, first + sizeof(wire));
}

struct DSIRequest
{
    DSIHeader header;
    ByteBuffer body; // The AFP command and its parameters, if there are any.
};

inline success_is_true read_request(int sock, DSIRequest &request)
{
    if (read_all(sock, &request.header, sizeof(request.header)).is_error())
        RETURN_ERROR_AS_FALSE();
    request.body.resize(request.header.length);
    return read_all(sock, request.body.data(), request.body.size());
}

struct DSIReply
{
    int32_t result = 0;
    ByteBuffer payload;
};

// A client that has gone does not matter to a test server.
inline void send_reply(int sock, const DSIRequest &request, const DSIReply &reply)
{
    DSIHeader header = request.header;
    header.is_reply = DSI_REPLY;
    header.result = static_cast<uint32_t>(reply.result);
    header.length = static_cast<uint32_t>(reply.payload.size());
    ByteBuffer packet = wire_bytes(header);
    packet.insert(packet.end(), reply.payload.begin(), reply.payload.end());
    (void)!afp_sock_write(sock, packet.data(), packet.size());
}

// Answers clients on a loopback socket, one after another. They have to
// disconnect before this is destroyed.
class AFPTestServer
{
public:
    // Called on the server's own thread.
    using Answer = std::function<DSIReply(const DSIRequest &request)>;

    explicit AFPTestServer(Answer answer)
        : _answer(std::move(answer)), _listener(listen_on_loopback(_port)),
          _responder([this] { answer_clients(); })
    {
    }

    ~AFPTestServer()
    {
        // A connection ends the accept() that waits for the next client.
        _stopping = true;
        sockaddr_in address = {};
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        address.sin_port = htons(static_cast<uint16_t>(_port));
        int waker = static_cast<int>(socket(AF_INET, SOCK_STREAM, 0));
        (void)!connect(waker, reinterpret_cast<sockaddr *>(&address), sizeof(address));
        afp_sock_close(waker);
        _responder.join();
        afp_sock_close(_listener);
    }

    AFPTestServer(const AFPTestServer &) = delete;
    AFPTestServer &operator=(const AFPTestServer &) = delete;

    int port() const { return _port; }

private:
    void answer_clients()
    {
        while (!_stopping)
        {
            int sock = static_cast<int>(accept(_listener, nullptr, nullptr));
            if (sock < 0) return;
            answer_client(sock);
            afp_sock_close(sock);
        }
    }

    void answer_client(int sock)
    {
        DSIRequest request;
        while (!_stopping && read_request(sock, request).is_success() &&
               request.header.command != DSI_DSICloseSession)
            send_reply(sock, request, _answer(request));
    }

    const Answer _answer;
    std::atomic<bool> _stopping{false};
    int _port = 0;
    const int _listener;
    std::thread _responder; // Last, as it uses the others.
};

#endif // AFP_TEST_SERVER_H
