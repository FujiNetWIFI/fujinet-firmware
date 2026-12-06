/**
 * NetworkProtocolTLS
 *
 * TLS client socket adapter; reads, writes and status come from NetworkProtocolTCP.
 */

#include "TLS.h"

#include "../../include/debug.h"
#include "status_error_codes.h"

#define TLS_CONNECT_TIMEOUT_MS 10000

NetworkProtocolTLS::NetworkProtocolTLS(std::string *rx_buf, std::string *tx_buf, std::string *sp_buf)
    : NetworkProtocolTCP(rx_buf, tx_buf, sp_buf)
{
    Debug_printf("NetworkProtocolTLS::ctor\r\n");
}

NetworkProtocolTLS::~NetworkProtocolTLS()
{
    Debug_printf("NetworkProtocolTLS::dtor\r\n");
}

fujiError_t NetworkProtocolTLS::open(PeoplesUrlParser *urlParser, fileAccessMode_t access,
                                     netProtoTranslation_t translate)
{
    // TCP's open would listen or connect a plain socket.
    NetworkProtocol::open(urlParser, access, translate);

    // Client only, and no default port: TLS services share no common one.
    if (opened_url->host.empty() || opened_url->port.empty())
    {
        error = NDEV_STATUS::INVALID_DEVICESPEC;
        return FUJI_ERROR::UNSPECIFIED;
    }

    if (opened_url->queryParam("verify") == "0")
        _client.setVerify(TLS_VERIFY::NONE);

    Debug_printf("NetworkProtocolTLS::open(%s:%s)\r\n", opened_url->host.c_str(),
                 opened_url->port.c_str());

    if (!_client.connect(opened_url->host, opened_url->getPort(), TLS_CONNECT_TIMEOUT_MS))
    {
        error = NDEV_STATUS::CONNECTION_REFUSED;
        return FUJI_ERROR::UNSPECIFIED;
    }

    error = NDEV_STATUS::SUCCESS;
    return FUJI_ERROR::NONE;
}

fujiError_t NetworkProtocolTLS::close()
{
    Debug_printf("NetworkProtocolTLS::close()\r\n");

    NetworkProtocolTCP::close();
    _client.stop();

    return FUJI_ERROR::NONE;
}

bool NetworkProtocolTLS::client_connected()
{
    // Like fnTcpClient::connected(), look at the socket now, so a close shows without a READ.
    _client.available();
    return _client.connected();
}

size_t NetworkProtocolTLS::client_available()
{
    return _client.available();
}

size_t NetworkProtocolTLS::client_read(uint8_t *buf, size_t size)
{
    return _client.read(buf, size);
}

size_t NetworkProtocolTLS::client_write(const uint8_t *buf, size_t size)
{
    return _client.write(buf, size);
}
