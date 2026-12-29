/**
 * fnTcpClientSecure - TLS client socket (esp-tls on ESP, mongoose on PC).
 */

#include "fnTcpClientSecure.h"

#include <algorithm>
#include <cstring>

#include "../../include/debug.h"
#include "fnSystem.h"
#include "fnTcpClient.h"

#ifdef ESP_PLATFORM
#include "esp_tls.h"
#include "mbedtls/ssl.h"
#include "esp_crt_bundle.h"
#include "lwip/sockets.h"
#include <fcntl.h>
#else
#include "mongoose.h"
#include <cstdlib>
#include <sstream>
#ifndef _WIN32
#include <fcntl.h>
#endif
#endif

// Longest single wait in fill(); readLine/readN loop until the caller's own deadline.
#define FNTLS_FILL_MS 2000
// How long write() waits for a peer that takes no data, as long as fnTcpClient does.
#define FNTLS_WRITE_MS 10000
// How long stop() waits for room to say goodbye.
#define FNTLS_CLOSE_MS 1000
// available() reads no further ahead than this, as fnTcpClient.
#define FNTLS_READ_AHEAD 2048

fnTcpClientSecure::fnTcpClientSecure() {}

fnTcpClientSecure::~fnTcpClientSecure() { stop(); }

static success_is_true set_non_blocking(int sockfd)
{
#if defined(_WIN32)
    unsigned long enable = 1;
    RETURN_SUCCESS_IF(ioctlsocket(sockfd, FIONBIO, &enable) == 0);
#else
    int flags = fcntl(sockfd, F_GETFL, 0);
    RETURN_SUCCESS_IF(flags >= 0 && fcntl(sockfd, F_SETFL, flags | O_NONBLOCK) >= 0);
#endif
}

// ─── ESP backend (esp-tls) ────────────────────────────────────────────────────
#ifdef ESP_PLATFORM

static esp_tls_cfg_t tls_config(TLS_VERIFY verify, uint32_t timeout_ms)
{
    esp_tls_cfg_t cfg = {};
    // With no CA source, esp-tls skips verification (CONFIG_ESP_TLS_SKIP_SERVER_CERT_VERIFY).
    if (verify == TLS_VERIFY::PEER)
        cfg.crt_bundle_attach = esp_crt_bundle_attach;
    cfg.timeout_ms = static_cast<int>(timeout_ms);
    return cfg;
}

bool fnTcpClientSecure::connect(const std::string &host, uint16_t port, uint32_t timeout_ms)
{
    _host = host;
    _rx.clear();

    esp_tls_cfg_t cfg = tls_config(_verify, timeout_ms);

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

    return prepare_socket().is_success();
}

success_is_true fnTcpClientSecure::startTls(fnTcpClient &plain, const std::string &host,
                                            uint32_t timeout_ms)
{
    stop();
    _host = host;
    _rx.clear();

    esp_tls_cfg_t cfg = tls_config(_verify, timeout_ms);
    esp_tls_t *tls = esp_tls_init();
    // esp-tls looks at its own deadline only between reads, so none may take long.
    if (tls == nullptr || plain.setTimeout(1) < 0
        || esp_tls_set_conn_state(tls, ESP_TLS_CONNECTING) != ESP_OK
        || esp_tls_set_conn_sockfd(tls, plain.fd()) != ESP_OK)
    {
        esp_tls_conn_destroy(tls);
        plain.stop();
        RETURN_ERROR_AS_FALSE();
    }
    plain.detach(); // esp-tls closes the socket from here on

    // The port is only for a new connection.
    int result = esp_tls_conn_new_sync(host.c_str(), static_cast<int>(host.size()), 0, &cfg, tls);
    if (result != 1)
    {
        Debug_printf("fnTcpClientSecure: TLS with %s failed (%d)\r\n", host.c_str(), result);
        esp_tls_conn_destroy(tls);
        RETURN_ERROR_AS_FALSE();
    }
    _tls = tls;

    return prepare_socket();
}

success_is_true fnTcpClientSecure::prepare_socket()
{
    if (esp_tls_get_conn_sockfd(static_cast<esp_tls_t *>(_tls), &_sockfd) != ESP_OK || _sockfd < 0)
    {
        stop();
        RETURN_ERROR_AS_FALSE();
    }
    // The socket never blocks; fill() and write() wait with select() instead.
    if (set_non_blocking(_sockfd).is_error())
    {
        Debug_printf("fnTcpClientSecure: cannot make the socket non-blocking\r\n");
        stop();
        RETURN_ERROR_AS_FALSE();
    }
    int nodelay = 1;
    setsockopt(_sockfd, IPPROTO_TCP, TCP_NODELAY, &nodelay, sizeof(nodelay));

    RETURN_SUCCESS_AS_TRUE();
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
    while (_rx.size() < FNTLS_READ_AHEAD && pull() > 0)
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
            if (!socket_ready(_sockfd, wrote, FNTLS_WRITE_MS))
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

void fnTcpClientSecure::send_close_notify()
{
    auto *ssl = static_cast<mbedtls_ssl_context *>(
        esp_tls_get_ssl_context(static_cast<esp_tls_t *>(_tls)));
    while (mbedtls_ssl_close_notify(ssl) == MBEDTLS_ERR_SSL_WANT_WRITE
           && socket_ready(_sockfd, ESP_TLS_ERR_SSL_WANT_WRITE, FNTLS_CLOSE_MS))
        ;
}

void fnTcpClientSecure::stop()
{
    if (_tls)
    {
        if (_sockfd >= 0)
            send_close_notify();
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

// SNI + CA verification.
void fnTcpClientSecure::init_tls(struct mg_connection *conn)
{
    struct mg_tls_opts opts = {};
#ifdef SKIP_SERVER_CERT_VERIFY
    opts.skip_verification = 1;
#else
    if (_verify == TLS_VERIFY::PEER)
        opts.ca = mg_str_n(_certStore.data(), _certStore.size());
#endif
    opts.name = mg_str(_host.c_str());
    mg_tls_init(conn, &opts);
    // Without a CA mongoose skips the hostname, and with it SNI; set it here.
    if (opts.ca.len == 0 && conn->is_tls)
    {
        int res = mbedtls_ssl_set_hostname(&static_cast<struct mg_tls *>(conn->tls)->ssl,
                                           _host.c_str());
        if (res != 0)
            mg_error(conn, "SNI %#x", -res);
    }
}

void fnTcpClientSecure::ev_handler(struct mg_connection *c, int ev, void *ev_data)
{
    fnTcpClientSecure *self = (fnTcpClientSecure *)c->fn_data;

    switch (ev)
    {
    case MG_EV_CONNECT:
        // mg_connect does not init TLS itself.
        self->init_tls(c);
        break;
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
    prepare_manager();

    std::string url = "tcp://" + host + ":" + std::to_string(port);
    _conn = mg_connect(_mgr, url.c_str(), ev_handler, this);

    return finish_handshake(timeout_ms).is_success();
}

success_is_true fnTcpClientSecure::startTls(fnTcpClient &plain, const std::string &host,
                                            uint32_t timeout_ms)
{
    stop();
    _host = host;
    prepare_manager();

    if (set_non_blocking(plain.fd()).is_success())
        _conn = mg_wrapfd(_mgr, plain.fd(), ev_handler, this);
    if (_conn == nullptr)
    {
        plain.stop();
        stop();
        RETURN_ERROR_AS_FALSE();
    }
    plain.detach(); // mongoose closes the socket from here on

    _conn->is_client = 1;
    init_tls(_conn);
    if (_conn != nullptr && _conn->is_tls_hs)
        mg_tls_handshake(_conn);
    return finish_handshake(timeout_ms);
}

void fnTcpClientSecure::prepare_manager()
{
    _rx.clear();
    _mgr = new mg_mgr();
    mg_mgr_init(_mgr);
    load_ca();
}

success_is_true fnTcpClientSecure::finish_handshake(uint32_t timeout_ms)
{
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
    RETURN_SUCCESS_IF(connected());
}

// A mongoose connection is usable once mg_tls_init() succeeded and the handshake finished.
bool fnTcpClientSecure::connected() const
{
    return _conn != nullptr && _conn->is_tls && !_conn->is_tls_hs;
}

size_t fnTcpClientSecure::available()
{
    if (_mgr != nullptr && _rx.size() < FNTLS_READ_AHEAD)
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
    if (!mg_send(_conn, buf, size))
        return 0;

    size_t left = _conn->send.len;
    uint64_t progress = fnSystem.millis();
    while (_conn != nullptr && (_conn->send.len > 0 || _conn->is_tls_throttled))
    {
        if (_conn->send.len != left)
        {
            left = _conn->send.len;
            progress = fnSystem.millis();
        }
        if (fnSystem.millis() - progress > FNTLS_WRITE_MS)
        {
            stop();
            break;
        }
        mg_mgr_poll(_mgr, 50);
    }
    return _conn != nullptr ? size : 0;
}

void fnTcpClientSecure::send_close_notify()
{
    uint64_t start = fnSystem.millis();
    while (_conn != nullptr
           && mbedtls_ssl_close_notify(&static_cast<struct mg_tls *>(_conn->tls)->ssl)
                  == MBEDTLS_ERR_SSL_WANT_WRITE
           && fnSystem.millis() - start < FNTLS_CLOSE_MS)
        mg_mgr_poll(_mgr, 10);
}

void fnTcpClientSecure::stop()
{
    if (connected())
        send_close_notify();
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

int fnTcpClientSecure::peek()
{
    return available() > 0 ? static_cast<uint8_t>(_rx.front()) : -1;
}

void fnTcpClientSecure::flush()
{
    while (available() > 0)
        _rx.clear();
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
