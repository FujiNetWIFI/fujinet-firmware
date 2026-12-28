#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <string>

#include "fnTcpClient.h"

namespace
{
// A connected client and the server's end of the same loopback connection.
struct Connection
{
    fnTcpClient client;
    int peer = -1;

    Connection()
    {
        int listener = socket(AF_INET, SOCK_STREAM, 0);
        sockaddr_in addr = {};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        socklen_t addr_len = sizeof(addr);
        REQUIRE(bind(listener, reinterpret_cast<sockaddr *>(&addr), addr_len) == 0);
        REQUIRE(listen(listener, 1) == 0);
        getsockname(listener, reinterpret_cast<sockaddr *>(&addr), &addr_len);
        REQUIRE(client.connect(addr.sin_addr.s_addr, ntohs(addr.sin_port), 3000));
        peer = accept(listener, nullptr, nullptr);
        close(listener);
        REQUIRE(peer >= 0);
    }

    ~Connection() { hangUp(); }

    // Returns once the client's socket has something to report.
    void send(const std::string &text)
    {
        REQUIRE(::send(peer, text.data(), text.size(), 0) == (ssize_t)text.size());
        fd_set readset;
        FD_ZERO(&readset);
        FD_SET(client.fd(), &readset);
        timeval tv = {3, 0};
        REQUIRE(select(client.fd() + 1, &readset, nullptr, nullptr, &tv) == 1);
    }

    void hangUp()
    {
        if (peer >= 0)
            close(peer);
        peer = -1;
    }

    std::string receive()
    {
        client.wait_readable(3000);
        std::string text(client.available(), '\0');
        client.read(reinterpret_cast<uint8_t *>(text.data()), text.size());
        return text;
    }
};
} // namespace

TEST_CASE("flush drops a reply still in the socket and keeps the connection")
{
    Connection c;
    c.send("226 old\r\n");
    c.client.flush();
    CHECK(c.client.connected());
    CHECK(c.client.available() == 0);

    c.send("229 new\r\n");
    CHECK(c.receive() == "229 new\r\n");
}

TEST_CASE("flush drops what available() already buffered and what came after it")
{
    Connection c;
    c.send("226 old\r\n");
    REQUIRE(c.client.available() == 9);
    c.send("421 older news\r\n");
    c.client.flush();
    CHECK(c.client.connected());
    CHECK(c.client.available() == 0);

    c.send("229 new\r\n");
    CHECK(c.receive() == "229 new\r\n");
}

TEST_CASE("flush returns when the server has closed with data still buffered")
{
    Connection c;
    c.send("bye\r\n");
    REQUIRE(c.client.available() == 5);
    c.hangUp();
    c.client.flush();
    CHECK(c.client.available() == 0);
}

TEST_CASE("flush with nothing received leaves the connection alone")
{
    Connection c;
    c.client.flush();
    CHECK(c.client.connected());

    fnTcpClient never_connected;
    never_connected.flush();
    CHECK(never_connected.available() == 0);
}

TEST_CASE("available takes a large transfer in pieces and loses none of it")
{
    Connection c;
    std::string sent;
    while (sent.size() < 5000)
        sent += std::to_string(sent.size()) + ",";
    c.send(sent);
    c.hangUp();

    std::string received;
    while (received.size() < sent.size())
    {
        std::string piece = c.receive();
        REQUIRE(!piece.empty());
        CHECK(piece.size() <= 2048);
        received += piece;
    }
    CHECK(received == sent);
}

TEST_CASE("flush drops more than available() takes at once")
{
    Connection c;
    c.send(std::string(5000, 'x'));
    c.client.flush();
    CHECK(c.client.connected());
    CHECK(c.client.available() == 0);
}
