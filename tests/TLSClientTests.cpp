#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <chrono>
#include <functional>
#include <thread>

#include "fnSystem.h"
#include "fnTcpClient.h"
#include "fnTcpClientSecure.h"
#include "peoples_url_parser.h"
#include "samlib.h"

// Only the platform clock is substituted; TCP, mongoose and mbedTLS are real.
SystemManager::SystemManager() {}
SystemManager fnSystem;
uint64_t SystemManager::millis()
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}

// utils.cpp's speech helper is never called here; the stub keeps SAM out of the link.
int sam(int argc, char **argv) { return 0; }

namespace
{
// Accepts one connection on a loopback port and hands it to the test's handler.
class LoopbackServer
{
public:
    explicit LoopbackServer(std::function<void(int)> handler)
    {
        _listener = socket(AF_INET, SOCK_STREAM, 0);
        sockaddr_in addr = {};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        REQUIRE(bind(_listener, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) == 0);
        socklen_t addr_len = sizeof(addr);
        getsockname(_listener, reinterpret_cast<sockaddr *>(&addr), &addr_len);
        _port = ntohs(addr.sin_port);
        REQUIRE(listen(_listener, 1) == 0);
        _thread = std::thread([this, handler] {
            int peer = accept(_listener, nullptr, nullptr);
            if (peer >= 0)
            {
                handler(peer);
                close(peer);
            }
        });
    }

    ~LoopbackServer()
    {
        shutdown(_listener, SHUT_RDWR);
        _thread.join();
        close(_listener);
    }

    uint16_t port() const { return _port; }

private:
    int _listener = -1;
    uint16_t _port = 0;
    std::thread _thread;
};
} // namespace

TEST_CASE("only verify=0 in the URL turns the certificate check off")
{
    CHECK(tls_verify_from(PeoplesUrlParser("FTPS://host/")) == TLS_VERIFY::PEER);
    CHECK(tls_verify_from(PeoplesUrlParser("FTPS://host/?verify=1")) == TLS_VERIFY::PEER);
    CHECK(tls_verify_from(PeoplesUrlParser("FTPS://host/?verify=0")) == TLS_VERIFY::NONE);
}

TEST_CASE("connect fails when the server closes before the TLS handshake")
{
    LoopbackServer server([](int) {});
    fnTcpClientSecure client;
    CHECK_FALSE(client.connect("127.0.0.1", server.port(), 3000));
    CHECK_FALSE(client.connected());
}

TEST_CASE("connect fails when the server rejects the TLS handshake")
{
    LoopbackServer server([](int peer) {
        char hello[2048];
        recv(peer, hello, sizeof(hello), 0);
        // A TLS record holding a fatal handshake_failure alert.
        const uint8_t alert[] = {0x15, 0x03, 0x03, 0x00, 0x02, 0x02, 0x28};
        send(peer, alert, sizeof(alert), 0);
    });
    fnTcpClientSecure client;
    CHECK_FALSE(client.connect("127.0.0.1", server.port(), 3000));
    CHECK_FALSE(client.connected());
}

TEST_CASE("connect gives up on a server that never answers the TLS handshake")
{
    LoopbackServer server([](int peer) {
        char drain[2048];
        while (recv(peer, drain, sizeof(drain), 0) > 0)
            ;
    });
    fnTcpClientSecure client;
    auto start = std::chrono::steady_clock::now();
    CHECK_FALSE(client.connect("127.0.0.1", server.port(), 500));
    CHECK_FALSE(client.connected());
    CHECK(std::chrono::steady_clock::now() - start >= std::chrono::milliseconds(500));
}

TEST_CASE("startTls gives up on a silent server and closes the connection")
{
    LoopbackServer server([](int peer) {
        char drain[2048];
        while (recv(peer, drain, sizeof(drain), 0) > 0)
            ;
    });
    fnTcpClient plain;
    REQUIRE(plain.connect("127.0.0.1", server.port(), 3000) == 1);
    fnTcpClientSecure client;
    CHECK(client.startTls(plain, "127.0.0.1", 500).is_error());
    CHECK_FALSE(client.connected());
    CHECK_FALSE(plain.connected());
}

TEST_CASE("startTls fails without a connection")
{
    fnTcpClient plain;
    fnTcpClientSecure client;
    CHECK(client.startTls(plain, "127.0.0.1", 500).is_error());
    CHECK_FALSE(client.connected());
}
