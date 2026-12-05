/**
 * Network Protocol base for byte-stream sockets (TCP, TLS)
 */

#ifndef NETWORKPROTOCOL_SOCKET
#define NETWORKPROTOCOL_SOCKET

#include "Protocol.h"

// Read, write and status for a connected stream socket; each scheme supplies its client.
class NetworkProtocolSocket : public NetworkProtocol
{
public:
    NetworkProtocolSocket(std::string *rx_buf, std::string *tx_buf, std::string *sp_buf);

    /**
     * @brief Read up to len bytes into rx_buf: fewer if fewer have arrived, an error if none have.
     * @return FUJI_ERROR::NONE on success, FUJI_ERROR::UNSPECIFIED on error
     */
    fujiError_t read(unsigned short len) override;

    /**
     * @brief Write len bytes from tx_buf to the client.
     * @return FUJI_ERROR::NONE on success, FUJI_ERROR::UNSPECIFIED on error
     */
    fujiError_t write(unsigned short len) override;

    fujiError_t status(NetworkStatus *status) override;

protected:
    size_t available() override;

    void status_client(NetworkStatus *status);

    // The scheme's client: none of these may wait for the peer.
    virtual bool client_connected() = 0;
    virtual size_t client_available() = 0;
    virtual size_t client_read(uint8_t *buf, size_t size) = 0;
    virtual size_t client_write(const uint8_t *buf, size_t size) = 0;
};

#endif /* NETWORKPROTOCOL_SOCKET */
