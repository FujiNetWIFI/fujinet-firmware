/**
 * Network Protocol implementation for TLS client sockets (tls://)
 */

#ifndef NETWORKPROTOCOL_TLS
#define NETWORKPROTOCOL_TLS

#include "TCP.h"

#include "fnTcpClientSecure.h"

// TCP's reads, writes and status over a TLS client; it never listens.
class NetworkProtocolTLS : public NetworkProtocolTCP
{
public:
    NetworkProtocolTLS(std::string *rx_buf, std::string *tx_buf, std::string *sp_buf);
    ~NetworkProtocolTLS() override;

    /**
     * @brief Connect to host:port; ?verify=0 skips the certificate check.
     * @return FUJI_ERROR::NONE on success, FUJI_ERROR::UNSPECIFIED on error
     */
    fujiError_t open(PeoplesUrlParser *urlParser, fileAccessMode_t access,
                     netProtoTranslation_t translate) override;

    fujiError_t close() override;

protected:
    fnTcpClientSecure _client;

    bool client_connected() override;
    size_t client_available() override;
    size_t client_read(uint8_t *buf, size_t size) override;
    size_t client_write(const uint8_t *buf, size_t size) override;
};

#endif /* NETWORKPROTOCOL_TLS */
