#include "FtpConnection.h"

#include <new>

success_is_true FtpConnection::connect(const std::string &host, uint16_t port, uint32_t timeout_ms)
{
    stop();
    RETURN_SUCCESS_IF(_plain.connect(host.c_str(), port, timeout_ms));
}

void FtpConnection::accept(const fnTcpClient &client)
{
    stop();
    _plain = client;
}

success_is_true FtpConnection::startTls(const std::string &host, TLS_VERIFY verify,
                                        uint32_t timeout_ms)
{
    // Anything already here came in clear text, so the server may not have sent it.
    _plain.flush();
    _local_ip = _plain.localIP();

    _tls.reset(new (std::nothrow) fnTcpClientSecure());
    if (_tls == nullptr)
    {
        stop();
        RETURN_ERROR_AS_FALSE();
    }
    _tls->setVerify(verify);
    if (_tls->startTls(_plain, host, timeout_ms).is_error())
    {
        stop();
        RETURN_ERROR_AS_FALSE();
    }
    RETURN_SUCCESS_AS_TRUE();
}

void FtpConnection::stop()
{
    _tls.reset();
    _plain.stop();
}

bool FtpConnection::connected()
{
    if (_tls == nullptr)
        return _plain.connected();
    _tls->available(); // looks at the socket, so a close shows without a read
    return _tls->connected();
}

size_t FtpConnection::available()
{
    return _tls != nullptr ? _tls->available() : _plain.available();
}

int FtpConnection::peek()
{
    return _tls != nullptr ? _tls->peek() : _plain.peek();
}

int FtpConnection::read()
{
    uint8_t data = 0;
    return read(&data, 1) == 1 ? data : -1;
}

int FtpConnection::read(uint8_t *buf, size_t size)
{
    return _tls != nullptr ? static_cast<int>(_tls->read(buf, size)) : _plain.read(buf, size);
}

void FtpConnection::flush()
{
    if (_tls != nullptr)
        _tls->flush();
    else
        _plain.flush();
}

size_t FtpConnection::write(const uint8_t *buf, size_t size)
{
    return _tls != nullptr ? _tls->write(buf, size) : _plain.write(buf, size);
}

size_t FtpConnection::write(const std::string &text)
{
    return write(reinterpret_cast<const uint8_t *>(text.data()), text.size());
}

int FtpConnection::setSocketOption(int option, char *value, size_t len)
{
    return _plain.setSocketOption(option, value, len);
}

in_addr_t FtpConnection::localIP() const
{
    return _tls != nullptr ? _local_ip : _plain.localIP();
}
