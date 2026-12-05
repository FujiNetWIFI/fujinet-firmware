/**
 * NetworkProtocolSocket
 *
 * Byte-stream socket protocol base: TCP and TLS supply the client.
 */

#include "Socket.h"

#include <vector>

#include "../../include/debug.h"
#include "status_error_codes.h"

NetworkProtocolSocket::NetworkProtocolSocket(std::string *rx_buf, std::string *tx_buf,
                                             std::string *sp_buf)
    : NetworkProtocol(rx_buf, tx_buf, sp_buf)
{
}

fujiError_t NetworkProtocolSocket::read(unsigned short len)
{
    Debug_printf("NetworkProtocolSocket::read(%u)\r\n", len);

    if (receiveBuffer->length() == 0)
    {
        std::vector<uint8_t> newData(len);
        // Never blocks, so a short count is just what has arrived so far.
        size_t actual_len = client_read(newData.data(), len);

        if (actual_len == 0)
        {
            error = NDEV_STATUS::SOCKET_TIMEOUT;
            return FUJI_ERROR::UNSPECIFIED;
        }

        // Add new data to buffer.
        receiveBuffer->insert(receiveBuffer->end(), newData.begin(), newData.begin() + actual_len);

        // Translate the freshly-read bytes exactly once.
        return NetworkProtocol::read(actual_len);
    }

    // receiveBuffer already holds translated data (e.g. auto-read during status);
    // return it without translating again, which would corrupt multi-byte native EOLs.
    error = NDEV_STATUS::SUCCESS;
    return FUJI_ERROR::NONE;
}

fujiError_t NetworkProtocolSocket::write(unsigned short len)
{
    Debug_printf("NetworkProtocolSocket::write(%u)\r\n", len);

    if (!client_connected())
    {
        transmitBuffer->clear();
        error = NDEV_STATUS::NOT_CONNECTED;
        return FUJI_ERROR::UNSPECIFIED;
    }

    // Call base class to do translation.
    len = translate_transmit_buffer();

    size_t actual_len = client_write(reinterpret_cast<const uint8_t *>(transmitBuffer->data()), len);

    // Sent or not, the data is gone: kept, a later WRITE would resend it and
    // translate it a second time.
    transmitBuffer->clear();

    if (actual_len != len)
    {
        Debug_printf("Short send. We sent %zu bytes, but asked to send %u bytes.\r\n", actual_len,
                     len);
        // The client stops itself on a send error, so a dead one was reset, not stalled.
        error = client_connected() ? NDEV_STATUS::SOCKET_TIMEOUT : NDEV_STATUS::CONNECTION_RESET;
        return FUJI_ERROR::UNSPECIFIED;
    }

    error = NDEV_STATUS::SUCCESS;
    return FUJI_ERROR::NONE;
}

fujiError_t NetworkProtocolSocket::status(NetworkStatus *status)
{
    status_client(status);
    NetworkProtocol::status(status);
    return FUJI_ERROR::NONE;
}

void NetworkProtocolSocket::status_client(NetworkStatus *status)
{
    status->connected = client_connected();
    status->error = status->connected ? error : NDEV_STATUS::END_OF_FILE;
}

size_t NetworkProtocolSocket::available()
{
    size_t avail = receiveBuffer->size();
    if (!avail)
        avail = client_available();
    return avail;
}
