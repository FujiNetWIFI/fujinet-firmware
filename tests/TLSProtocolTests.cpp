#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include "TLS.h"
#include "samlib.h"

FakePeer fake_peer;
FakeHandshake fake_handshake;

// utils.cpp's speech helper is never called here; the stub keeps SAM out of the link.
int sam(int argc, char **argv) { return 0; }

struct Session
{
    std::string received, transmit, special;
    NetworkProtocolTLS tls{&received, &transmit, &special};
    PeoplesUrlParser url;
    fujiError_t opened;

    Session(const char *spec = "TLS://capsule.example:1965/")
        : url(spec)
    {
        fake_peer = FakePeer();
        fake_handshake = FakeHandshake();
        opened = tls.open(&url, ACCESS_MODE::READWRITE, NETPROTO_TRANS::NONE);
    }
};

TEST_CASE("OPEN with no host or no port is an invalid devicespec and never connects")
{
    for (const char *spec : {"TLS://:1965/", "TLS://capsule.example/"})
    {
        Session session(spec);
        CHECK(session.opened != FUJI_ERROR::NONE);
        CHECK(session.tls.error == NDEV_STATUS::INVALID_DEVICESPEC);
        CHECK(fake_handshake.attempts == 0);
    }
}

TEST_CASE("OPEN checks the certificate unless the URL says verify=0")
{
    Session checked;
    REQUIRE(checked.opened == FUJI_ERROR::NONE);
    CHECK(fake_handshake.host == "capsule.example");
    CHECK(fake_handshake.port == 1965);
    CHECK(fake_handshake.verify == TLS_VERIFY::PEER);

    Session unchecked("TLS://capsule.example:1965?verify=0");
    REQUIRE(unchecked.opened == FUJI_ERROR::NONE);
    CHECK(fake_handshake.verify == TLS_VERIFY::NONE);
}

TEST_CASE("a failed handshake is a refused connection")
{
    fake_handshake = FakeHandshake();
    fake_handshake.refuse = true;
    std::string received, transmit, special;
    NetworkProtocolTLS tls{&received, &transmit, &special};
    PeoplesUrlParser url("TLS://capsule.example:1965/");
    CHECK(tls.open(&url, ACCESS_MODE::READWRITE, NETPROTO_TRANS::NONE) != FUJI_ERROR::NONE);
    CHECK(tls.error == NDEV_STATUS::CONNECTION_REFUSED);
}

TEST_CASE("a read shorter than asked keeps what arrived")
{
    Session session;
    fake_peer.inbound = "20 text/gemini\r\n";
    CHECK(session.tls.read(64) == FUJI_ERROR::NONE);
    CHECK(session.received == "20 text/gemini\r\n");
    CHECK(fake_peer.inbound.empty());
}

TEST_CASE("a read with nothing waiting is a timeout and adds nothing")
{
    Session session;
    CHECK(session.tls.read(10) != FUJI_ERROR::NONE);
    CHECK(session.tls.error == NDEV_STATUS::SOCKET_TIMEOUT);
    CHECK(session.received.empty());
}

TEST_CASE("what the server sent before closing is still read, and STATUS reports the end")
{
    Session session;
    fake_peer.inbound = "BYE";
    fake_peer.closed = true;

    NetworkStatus status;
    session.tls.status(&status);
    CHECK(status.connected == 0);
    CHECK(status.error == NDEV_STATUS::END_OF_FILE);

    CHECK(session.tls.read(3) == FUJI_ERROR::NONE);
    CHECK(session.received == "BYE");
}

TEST_CASE("a WRITE after the server closed is refused and its data dropped")
{
    Session session;
    fake_peer.closed = true;
    session.transmit = "gemini://capsule.example/\r\n";
    CHECK(session.tls.write(session.transmit.size()) != FUJI_ERROR::NONE);
    CHECK(session.tls.error == NDEV_STATUS::NOT_CONNECTED);
    CHECK(session.transmit.empty());
    CHECK(fake_peer.received.empty());
}

TEST_CASE("a short write is a timeout while connected and a reset once the session died")
{
    Session session;
    fake_peer.write_limit = 1;
    session.transmit = "BB";
    CHECK(session.tls.write(2) != FUJI_ERROR::NONE);
    CHECK(session.tls.error == NDEV_STATUS::SOCKET_TIMEOUT);
    CHECK(session.transmit.empty());

    fake_peer.write_limit = SIZE_MAX;
    fake_peer.reset_on_write = true;
    session.transmit = "B";
    CHECK(session.tls.write(1) != FUJI_ERROR::NONE);
    CHECK(session.tls.error == NDEV_STATUS::CONNECTION_RESET);
}

TEST_CASE("a STATUS from the interrupt poll reads ahead, as it does for TCP")
{
    Session session;
    fake_peer.inbound = "20 ";
    NetworkStatus status;
    session.tls.fromInterrupt = true;
    session.tls.status(&status);
    CHECK(session.received == "20 ");
}

TEST_CASE("ACCEPT and CLOSE CLIENT on a TLS socket report that nothing is listening")
{
    Session session;
    CHECK(session.tls.accept_connection() != FUJI_ERROR::NONE);
    CHECK(session.tls.error == NDEV_STATUS::SERVER_NOT_RUNNING);
    CHECK(session.tls.close_client_connection() != FUJI_ERROR::NONE);
    CHECK(session.tls.error == NDEV_STATUS::SERVER_NOT_RUNNING);

    NetworkStatus status;
    session.tls.status(&status);
    CHECK(status.connected == 1);
}
