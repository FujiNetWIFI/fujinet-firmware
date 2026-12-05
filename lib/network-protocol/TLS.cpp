/**
 * NetworkProtocolTLS
 *
 * TLS client socket adapter, with the read, write and status behavior of TCP.
 */

#include "TLS.h"

#include <vector>

#include "../../include/debug.h"
#include "status_error_codes.h"

#define TLS_CONNECT_TIMEOUT_MS 10000

NetworkProtocolTLS::NetworkProtocolTLS(std::string *rx_buf, std::string *tx_buf, std::string *sp_buf)
    : NetworkProtocol(rx_buf, tx_buf, sp_buf)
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

    NetworkProtocol::close();
    _client.stop();

    return FUJI_ERROR::NONE;
}

fujiError_t NetworkProtocolTLS::read(unsigned short len)
{
    Debug_printf("NetworkProtocolTLS::read(%u)\r\n", len);

    if (receiveBuffer->length() == 0)
    {
        std::vector<uint8_t> newData(len);
        size_t actual_len = _client.read(newData.data(), len);

        if (actual_len == 0)
        {
            error = NDEV_STATUS::SOCKET_TIMEOUT;
            return FUJI_ERROR::UNSPECIFIED;
        }

        receiveBuffer->insert(receiveBuffer->end(), newData.begin(), newData.begin() + actual_len);

        // Translate the freshly-read bytes exactly once.
        return NetworkProtocol::read(actual_len);
    }

    // receiveBuffer already holds translated data (e.g. auto-read during status);
    // return it without translating again, which would corrupt multi-byte native EOLs.
    error = NDEV_STATUS::SUCCESS;
    return FUJI_ERROR::NONE;
}

fujiError_t NetworkProtocolTLS::write(unsigned short len)
{
    Debug_printf("NetworkProtocolTLS::write(%u)\r\n", len);

    if (!_client.connected())
    {
        transmitBuffer->clear();
        error = NDEV_STATUS::NOT_CONNECTED;
        return FUJI_ERROR::UNSPECIFIED;
    }

    len = translate_transmit_buffer();
    size_t actual_len = _client.write(transmitBuffer->substr(0, len));

    // Sent or not, the data is gone: kept, a later WRITE would resend it and
    // translate it a second time.
    transmitBuffer->clear();

    if (actual_len != len)
    {
        Debug_printf("Short send. Sent %zu of %u bytes.\r\n", actual_len, len);
        // The client stops itself on a send error, so a dead one was reset, not stalled.
        error = _client.connected() ? NDEV_STATUS::SOCKET_TIMEOUT : NDEV_STATUS::CONNECTION_RESET;
        return FUJI_ERROR::UNSPECIFIED;
    }

    error = NDEV_STATUS::SUCCESS;
    return FUJI_ERROR::NONE;
}

fujiError_t NetworkProtocolTLS::status(NetworkStatus *status)
{
    // Reading first notices a close that no READ has run into yet.
    _client.available();
    status->connected = _client.connected();
    status->error = status->connected ? error : NDEV_STATUS::END_OF_FILE;

    NetworkProtocol::status(status);

    return FUJI_ERROR::NONE;
}

size_t NetworkProtocolTLS::available()
{
    size_t avail = receiveBuffer->size();
    if (!avail)
        avail = _client.available();
    return avail;
}
