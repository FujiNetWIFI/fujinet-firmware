#ifndef FNTCPCLIENTSECURE_H
#define FNTCPCLIENTSECURE_H

#include <cstdint>
#include <string>

#include "global_types.h"

class fnTcpClient;
class PeoplesUrlParser;

#ifndef ESP_PLATFORM
struct mg_mgr;
struct mg_connection;
#endif

// Whether the handshake checks the server's certificate chain and name. SNI is sent either way.
enum class TLS_VERIFY
{
    PEER,
    NONE,
};

// NONE if the URL says ?verify=0, otherwise PEER.
TLS_VERIFY tls_verify_from(const PeoplesUrlParser &url);

/**
 * TLS client socket: blocking line- and exact-count reads for text protocols such
 * as IMAPS, and non-blocking reads for the N: TLS adapter and FTP. ESP builds use esp-tls
 * (with the mbedTLS certificate bundle); PC builds use mongoose (mg_tls), the same
 * stack as mgHttpClient.
 */
class fnTcpClientSecure
{
public:
    fnTcpClientSecure();
    ~fnTcpClientSecure();
    fnTcpClientSecure(const fnTcpClientSecure &) = delete;
    fnTcpClientSecure &operator=(const fnTcpClientSecure &) = delete;

    // Takes effect at the next connect() or startTls().
    void setVerify(TLS_VERIFY verify) { _verify = verify; }

    // Connect + TLS handshake to host:port. Returns true on success.
    bool connect(const std::string &host, uint16_t port, uint32_t timeout_ms = 15000);
    // TLS handshake with host over a connection that plain already has. Takes the
    // socket out of plain, and closes it if the handshake fails.
    success_is_true startTls(fnTcpClient &plain, const std::string &host,
                             uint32_t timeout_ms = 15000);
    // True from a finished handshake until the session closes or fails.
    bool connected() const;

    // Read one CRLF-terminated line; the terminator is consumed and CR/LF stripped
    // from out. Returns false on timeout or close-with-no-data.
    bool readLine(std::string &out, uint32_t timeout_ms = 15000);

    // Read exactly n bytes. Returns false if the connection closes or times out first.
    bool readN(std::string &out, size_t n, uint32_t timeout_ms = 30000);

    // Bytes received and decrypted so far; never waits for more. The rest of a long
    // transfer stays in the socket until these are read.
    size_t available();

    // Copy up to size received bytes into buf; never waits for more.
    size_t read(uint8_t *buf, size_t size);

    // The next received byte, or -1 if there is none.
    int peek();
    // Drop what was received so far.
    void flush();

    // Waits until the socket has taken the data; returns the bytes sent.
    size_t write(const uint8_t *buf, size_t size);
    size_t write(const std::string &text);
    void stop();

private:
    // Append one backend read to _rx: returns >0 bytes read, 0 on timeout, -1 on close/error.
    int fill(uint32_t timeout_ms);
    // Tell the peer that the data ends here, so it can tell that from a broken connection.
    void send_close_notify();

    std::string _rx;   // buffered received (decrypted) bytes
    std::string _host; // remote host, kept for SNI
    TLS_VERIFY _verify = TLS_VERIFY::PEER;

#ifdef ESP_PLATFORM
    void *_tls = nullptr; // esp_tls_t*
    int _sockfd = -1;
    // One non-blocking read into _rx: returns >0 bytes read, 0 if none are ready, -1 on close/error.
    int pull();
    // Set up the socket of a finished handshake.
    success_is_true prepare_socket();
#else
    struct mg_mgr *_mgr = nullptr;
    struct mg_connection *_conn = nullptr;
    std::string _certStore; // owns the CA PEM bytes referenced during the handshake
    void load_ca();
    // Create the mongoose manager and load what the handshake needs.
    void prepare_manager();
    void init_tls(struct mg_connection *conn);
    // Run mongoose until the handshake is done.
    success_is_true finish_handshake(uint32_t timeout_ms);
    static void ev_handler(struct mg_connection *c, int ev, void *ev_data);
#endif
};

#endif // FNTCPCLIENTSECURE_H
