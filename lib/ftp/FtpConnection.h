#ifndef FTPCONNECTION_H
#define FTPCONNECTION_H

#include <cstdint>
#include <memory>
#include <string>

#include "fnTcpClient.h"
#include "fnTcpClientSecure.h"
#include "global_types.h"

/**
 * A control or data connection of the FTP client. It starts in clear text, and
 * startTls() protects it with TLS from there on.
 */
class FtpConnection
{
public:
    success_is_true connect(const std::string &host, uint16_t port, uint32_t timeout_ms);
    // Use a connection that the server made to us.
    void accept(const fnTcpClient &client);
    success_is_true startTls(const std::string &host, TLS_VERIFY verify, uint32_t timeout_ms);
    bool isSecure() const { return _tls != nullptr; }
    void stop();

    bool connected();
    size_t available();
    int peek();
    // One byte, or -1 if there is none.
    int read();
    int read(uint8_t *buf, size_t size);
    void flush();
    size_t write(const uint8_t *buf, size_t size);
    size_t write(const std::string &text);

    // Before startTls() only.
    int setSocketOption(int option, char *value, size_t len);
    in_addr_t localIP() const;

private:
    fnTcpClient _plain;
    std::unique_ptr<fnTcpClientSecure> _tls; // in use from startTls() on
    in_addr_t _local_ip = 0;                 // while _tls has the socket
};

#endif // FTPCONNECTION_H
