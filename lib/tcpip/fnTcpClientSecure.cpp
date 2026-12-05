/**
 * fnTcpClientSecure - TLS client socket (esp-tls on ESP, mongoose on PC).
 */

#include "fnTcpClientSecure.h"

#include <algorithm>
#include <cstring>

#include "../../include/debug.h"
#include "fnSystem.h"

#ifdef ESP_PLATFORM
#include "esp_tls.h"
#include "esp_crt_bundle.h"
#include "lwip/sockets.h"
#include <fcntl.h>
#else
#include "mongoose.h"
#include <cstdlib>
#include <sstream>
#endif

// Longest single wait in fill() or write(); readLine/readN loop until the
// caller's own deadline.
#define FNTLS_FILL_MS 2000

fnTcpClientSecure::fnTcpClientSecure() {}

fnTcpClientSecure::~fnTcpClientSecure() { stop(); }

// ─── ESP backend (esp-tls) ────────────────────────────────────────────────────
#ifdef ESP_PLATFORM

bool fnTcpClientSecure::connect(const std::string &host, uint16_t port, uint32_t timeout_ms)
{
    _host = host;
    _rx.clear();

    esp_tls_cfg_t cfg = {};
    // With no CA source, esp-tls skips verification (CONFIG_ESP_TLS_SKIP_SERVER_CERT_VERIFY).
    if (_verify == TLS_VERIFY::PEER)
        cfg.crt_bundle_attach = esp_crt_bundle_attach;
    cfg.timeout_ms = (int)timeout_ms;

    esp_tls_t *tls = esp_tls_init();
    if (!tls)
        return false;

    int r = esp_tls_conn_new_sync(host.c_str(), (int)host.size(), (int)port, &cfg, tls);
    if (r != 1)
    {
        Debug_printf("fnTcpClientSecure: TLS connect to %s:%u failed (%d)\r\n", host.c_str(), port, r);
        esp_tls_conn_destroy(tls);
        return false;
    }
    _tls = tls;

    if (esp_tls_get_conn_sockfd(tls, &_sockfd) != ESP_OK || _sockfd < 0)
    {
        stop();
        return false;
    }
    // The socket never blocks; fill() and write() wait with select() instead.
    int flags = fcntl(_sockfd, F_GETFL, 0);
    if (flags < 0 || fcntl(_sockfd, F_SETFL, flags | O_NONBLOCK) < 0)
    {
        Debug_printf("fnTcpClientSecure: cannot make the socket non-blocking\r\n");
        stop();
        return false;
    }
    int nodelay = 1;
    setsockopt(_sockfd, IPPROTO_TCP, TCP_NODELAY, &nodelay, sizeof(nodelay));

    return true;
}

bool fnTcpClientSecure::connected() const
{
    return _tls != nullptr;
}

// Whether the socket becomes ready, within timeout_ms, for what esp-tls asked for.
static bool socket_ready(int sockfd, int tls_want, uint32_t timeout_ms)
{
    fd_set ready;
    FD_ZERO(&ready);
    FD_SET(sockfd, &ready);
    struct timeval wait_time;
    wait_time.tv_sec = timeout_ms / 1000;
    wait_time.tv_usec = (timeout_ms % 1000) * 1000;
    bool sending = tls_want == ESP_TLS_ERR_SSL_WANT_WRITE;
    return select(sockfd + 1, sending ? nullptr : &ready, sending ? &ready : nullptr, nullptr,
                  &wait_time) > 0;
}

int fnTcpClientSecure::pull()
{
    if (!_tls)
        return -1;
    uint8_t buf[512];
    int got = esp_tls_conn_read(static_cast<esp_tls_t *>(_tls), buf, sizeof(buf));
    if (got > 0)
    {
        _rx.append(reinterpret_cast<char *>(buf), got);
        return got;
    }
    if (got == ESP_TLS_ERR_SSL_WANT_READ || got == ESP_TLS_ERR_SSL_WANT_WRITE)
        return 0; // no whole record yet
    stop();       // got == 0 (closed) or error
    return -1;
}

int fnTcpClientSecure::fill(uint32_t timeout_ms)
{
    if (!_tls)
        return -1;
    // mbedTLS may already hold decrypted bytes the socket no longer shows.
    if (esp_tls_get_bytes_avail(static_cast<esp_tls_t *>(_tls)) <= 0
        && !socket_ready(_sockfd, ESP_TLS_ERR_SSL_WANT_READ, timeout_ms))
        return 0;
    return pull();
}

size_t fnTcpClientSecure::available()
{
    while (pull() > 0)
        ;
    return _rx.size();
}

size_t fnTcpClientSecure::write(const uint8_t *buf, size_t size)
{
    if (!_tls)
        return 0;
    size_t sent = 0;
    while (sent < size)
    {
        int wrote = esp_tls_conn_write(static_cast<esp_tls_t *>(_tls), buf + sent, size - sent);
        if (wrote > 0)
            sent += wrote;
        else if (wrote == ESP_TLS_ERR_SSL_WANT_READ || wrote == ESP_TLS_ERR_SSL_WANT_WRITE)
        {
            if (!socket_ready(_sockfd, wrote, FNTLS_FILL_MS))
                break;
        }
        else
        {
            stop();
            break;
        }
    }
    return sent;
}

void fnTcpClientSecure::stop()
{
    if (_tls)
    {
        esp_tls_conn_destroy((esp_tls_t *)_tls);
        _tls = nullptr;
    }
    _sockfd = -1;
}

// ─── PC backend (mongoose) ────────────────────────────────────────────────────
#else

// Load the system CA bundle, keeping only CERTIFICATE blocks (mongoose's mbedTLS
// loader treats the buffer as PEM only when it starts with '-'). Mirrors
// mgWebSocketClient::load_ca / mgHttpClient.
void fnTcpClientSecure::load_ca()
{
#if defined(_WIN32)
    mg_str tempCa = mg_file_read(&mg_fs_posix, "data/ca.pem");
#elif defined(__linux__)
    mg_str tempCa = mg_file_read(&mg_fs_posix, "/etc/ssl/certs/ca-certificates.crt");
#else
    mg_str tempCa = mg_file_read(&mg_fs_posix, "/etc/ssl/cert.pem");
#endif
    if (tempCa.len == 0)
    {
        if (tempCa.buf != nullptr)
            free((void *)tempCa.buf);
        tempCa = mg_file_read(&mg_fs_posix, "data/ca.pem");
    }

    _certStore.clear();
    if (tempCa.buf != nullptr)
    {
        std::istringstream certStream(std::string(tempCa.buf, tempCa.len));
        std::string line;
        bool inCertBlock = false;
        while (std::getline(certStream, line))
        {
            if (line.find("-----BEGIN CERTIFICATE-----") != std::string::npos)
                inCertBlock = true;
            if (inCertBlock)
                _certStore += line + "\n";
            if (line.find("-----END CERTIFICATE-----") != std::string::npos)
                inCertBlock = false;
        }
        free((void *)tempCa.buf);
    }
}

void fnTcpClientSecure::ev_handler(struct mg_connection *c, int ev, void *ev_data)
{
    fnTcpClientSecure *self = (fnTcpClientSecure *)c->fn_data;

    switch (ev)
    {
    case MG_EV_CONNECT:
    {
        // mg_connect does not init TLS itself; do it here (SNI + CA verification).
        struct mg_tls_opts opts = {};
#ifdef SKIP_SERVER_CERT_VERIFY
        opts.skip_verification = 1;
#else
        if (self->_verify == TLS_VERIFY::PEER)
            opts.ca = mg_str_n(self->_certStore.data(), self->_certStore.size());
#endif
        opts.name = mg_str(self->_host.c_str());
        mg_tls_init(c, &opts);
        // Without a CA mongoose skips the hostname, and with it SNI; set it here.
        if (opts.ca.len == 0 && c->is_tls)
        {
            int res = mbedtls_ssl_set_hostname(&static_cast<struct mg_tls *>(c->tls)->ssl,
                                               self->_host.c_str());
            if (res != 0)
                mg_error(c, "SNI %#x", -res);
        }
        break;
    }
    case MG_EV_READ:
        self->_rx.append((const char *)c->recv.buf, c->recv.len);
        mg_iobuf_del(&c->recv, 0, c->recv.len);
        break;
    case MG_EV_ERROR:
    case MG_EV_CLOSE:
        self->_conn = nullptr;
        break;
    default:
        break;
    }
}

bool fnTcpClientSecure::connect(const std::string &host, uint16_t port, uint32_t timeout_ms)
{
    _host = host;
    _rx.clear();

    _mgr = new mg_mgr();
    mg_mgr_init(_mgr);
    load_ca();

    std::string url = "tcp://" + host + ":" + std::to_string(port);
    _conn = mg_connect(_mgr, url.c_str(), ev_handler, this);

    uint64_t start = fnSystem.millis();
    while (_conn != nullptr && !connected())
    {
        if (fnSystem.millis() - start > timeout_ms)
        {
            stop();
            break;
        }
        mg_mgr_poll(_mgr, 50);
    }
    return connected();
}

// A mongoose connection is usable once mg_tls_init() succeeded and the handshake finished.
bool fnTcpClientSecure::connected() const
{
    return _conn != nullptr && _conn->is_tls && !_conn->is_tls_hs;
}

size_t fnTcpClientSecure::available()
{
    if (_mgr != nullptr)
        mg_mgr_poll(_mgr, 0);
    return _rx.size();
}

int fnTcpClientSecure::fill(uint32_t timeout_ms)
{
    if (_mgr == nullptr)
        return -1;
    size_t before = _rx.size();
    uint64_t start = fnSystem.millis();
    do
    {
        mg_mgr_poll(_mgr, 50);
        if (_rx.size() > before)
            return (int)(_rx.size() - before);
        if (_conn == nullptr)
            return -1;
    } while (fnSystem.millis() - start <= timeout_ms);
    return 0;
}

size_t fnTcpClientSecure::write(const uint8_t *buf, size_t size)
{
    if (_conn == nullptr)
        return 0;
    mg_send(_conn, buf, size);
    mg_mgr_poll(_mgr, 0);
    return size;
}

void fnTcpClientSecure::stop()
{
    if (_conn != nullptr)
    {
        _conn->is_draining = 1;
        mg_mgr_poll(_mgr, 0);
        _conn = nullptr;
    }
    if (_mgr != nullptr)
    {
        mg_mgr_free(_mgr);
        delete _mgr;
        _mgr = nullptr;
    }
}

#endif // ESP_PLATFORM

// ─── shared line / count reads ────────────────────────────────────────────────

size_t fnTcpClientSecure::write(const std::string &text)
{
    return write(reinterpret_cast<const uint8_t *>(text.data()), text.size());
}

size_t fnTcpClientSecure::read(uint8_t *buf, size_t size)
{
    size_t count = std::min(size, available());
    memcpy(buf, _rx.data(), count);
    _rx.erase(0, count);
    return count;
}

bool fnTcpClientSecure::readLine(std::string &out, uint32_t timeout_ms)
{
    uint64_t start = fnSystem.millis();
    for (;;)
    {
        size_t nl = _rx.find('\n');
        if (nl != std::string::npos)
        {
            out = _rx.substr(0, nl);
            if (!out.empty() && out.back() == '\r')
                out.pop_back();
            _rx.erase(0, nl + 1);
            return true;
        }
        uint64_t elapsed = fnSystem.millis() - start;
        if (elapsed >= timeout_ms)
            return false;
        int r = fill((uint32_t)(timeout_ms - elapsed) < FNTLS_FILL_MS
                         ? (uint32_t)(timeout_ms - elapsed)
                         : FNTLS_FILL_MS);
        if (r < 0)
        {
            // connection closed: hand back any trailing partial line
            if (!_rx.empty())
            {
                out.swap(_rx);
                _rx.clear();
                if (!out.empty() && out.back() == '\r')
                    out.pop_back();
                return true;
            }
            return false;
        }
    }
}

bool fnTcpClientSecure::readN(std::string &out, size_t n, uint32_t timeout_ms)
{
    uint64_t start = fnSystem.millis();
    while (_rx.size() < n)
    {
        uint64_t elapsed = fnSystem.millis() - start;
        if (elapsed >= timeout_ms)
            return false;
        int r = fill((uint32_t)(timeout_ms - elapsed) < FNTLS_FILL_MS
                         ? (uint32_t)(timeout_ms - elapsed)
                         : FNTLS_FILL_MS);
        if (r < 0)
            return false;
    }
    out.assign(_rx, 0, n);
    _rx.erase(0, n);
    return true;
}
