#ifndef TCP_HARNESS_FNTCPCLIENTSECURE_H
#define TCP_HARNESS_FNTCPCLIENTSECURE_H

// Test stand-in for lib/tcpip/fnTcpClientSecure.h: one TLS session to fake_peer.

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>

#include "fnTcpClient.h"
#include "peoples_url_parser.h"

enum class TLS_VERIFY
{
    PEER,
    NONE,
};

inline TLS_VERIFY tls_verify_from(const PeoplesUrlParser &url)
{
    return url.queryParam("verify") == "0" ? TLS_VERIFY::NONE : TLS_VERIFY::PEER;
}

struct FakeHandshake
{
    std::string host;                     // where the last connect() went
    uint16_t port = 0;
    TLS_VERIFY verify = TLS_VERIFY::PEER; // what it asked of the certificate
    int attempts = 0;                     // connect() calls
    bool refuse = false;                  // the handshake fails
};

extern FakeHandshake fake_handshake;

class fnTcpClientSecure
{
public:
    void setVerify(TLS_VERIFY verify) { _verify = verify; }

    bool connect(const std::string &host, uint16_t port, uint32_t = 15000)
    {
        fake_handshake.host = host;
        fake_handshake.port = port;
        fake_handshake.verify = _verify;
        fake_handshake.attempts++;
        _connected = !fake_handshake.refuse;
        return _connected;
    }

    bool connected() const { return _connected && !fake_peer.closed; }
    void stop() { _connected = false; }

    // Bytes the peer sent before closing stay readable, as with the real client.
    size_t available() { return fake_peer.inbound.size(); }

    size_t read(uint8_t *buf, size_t size)
    {
        size_t count = std::min(available(), size);
        memcpy(buf, fake_peer.inbound.data(), count);
        fake_peer.inbound.erase(0, count);
        return count;
    }

    size_t write(const uint8_t *buf, size_t size)
    {
        if (fake_peer.reset_on_write)
            stop();
        if (!connected())
            return 0;
        size_t count = std::min(size, fake_peer.write_limit);
        fake_peer.received.append(reinterpret_cast<const char *>(buf), count);
        return count;
    }

private:
    TLS_VERIFY _verify = TLS_VERIFY::PEER;
    bool _connected = false;
};

#endif
