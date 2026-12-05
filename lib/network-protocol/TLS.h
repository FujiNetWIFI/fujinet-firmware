/**
 * Network Protocol implementation for TLS client sockets (tls://)
 */

#ifndef NETWORKPROTOCOL_TLS
#define NETWORKPROTOCOL_TLS

#include "Protocol.h"

#include "fnTcpClientSecure.h"

class NetworkProtocolTLS : public NetworkProtocol
{
public:
    NetworkProtocolTLS(std::string *rx_buf, std::string *tx_buf, std::string *sp_buf);
    virtual ~NetworkProtocolTLS();

    /**
     * @brief Connect to host:port; ?verify=0 skips the certificate check.
     * @return FUJI_ERROR::NONE on success, FUJI_ERROR::UNSPECIFIED on error
     */
    fujiError_t open(PeoplesUrlParser *urlParser, fileAccessMode_t access,
                     netProtoTranslation_t translate) override;

    fujiError_t close() override;

    /**
     * @brief Read up to len bytes into rx_buf: fewer if fewer have arrived, an error if none have.
     */
    fujiError_t read(unsigned short len) override;

    fujiError_t write(unsigned short len) override;

    fujiError_t status(NetworkStatus *status) override;

protected:
    fnTcpClientSecure _client;

    size_t available() override;
};

#endif /* NETWORKPROTOCOL_TLS */
