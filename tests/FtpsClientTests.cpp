#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>
#include <string>
#include <thread>
#include <vector>

#include <mbedtls/ctr_drbg.h>
#include <mbedtls/entropy.h>
#include <mbedtls/pk.h>
#include <mbedtls/ssl.h>
#include <mbedtls/version.h>
#include <mbedtls/x509_crt.h>
#if MBEDTLS_VERSION_NUMBER >= 0x03000000 && defined(MBEDTLS_PSA_CRYPTO_C)
#include <psa/crypto.h>
#endif

#include "fnFTP.h"
#include "fnSystem.h"
#include "peoples_url_parser.h"

// Only the platform clock is substituted; TCP, mongoose and mbedTLS are real.
SystemManager fnSystem;
SystemManager::SystemManager() {}
void SystemManager::delay(uint32_t ms)
{
    std::this_thread::sleep_for(std::chrono::milliseconds(ms));
}
uint64_t SystemManager::millis()
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}

// utils.cpp's speech helper is never called here; the stub keeps SAM out of the link.
int sam(int argc, char **argv) { return 0; }

namespace
{
constexpr long FILE_SIZE = 3000000;

// Self-signed, for localhost and 127.0.0.1, only for these tests.
const std::string SERVER_KEY =
    "-----BEGIN PRIVATE KEY-----\n"
    "MIGHAgEAMBMGByqGSM49AgEGCCqGSM49AwEHBG0wawIBAQQgNBsog/s8HoYw+oZ+\n"
    "7SrdIKi74T4hSTH7byLa9ljV6eyhRANCAAQyh/dmJ1QgtNM6h5seYJXHIs4FyuG7\n"
    "hwkuqYwYYOHxBgNZVGAzXtHBaTEJTVzWHddULWIEbfNqjaf4HrjfhVI7\n"
    "-----END PRIVATE KEY-----\n";
const std::string SERVER_CERT =
    "-----BEGIN CERTIFICATE-----\n"
    "MIIBmjCCAUGgAwIBAgIURs90/69o6azCyLfBXc7OdJKEdQowCgYIKoZIzj0EAwIw\n"
    "FDESMBAGA1UEAwwJbG9jYWxob3N0MCAXDTI2MTIyOTE4MjkwOFoYDzIxMjYxMjA1\n"
    "MTgyOTA4WjAUMRIwEAYDVQQDDAlsb2NhbGhvc3QwWTATBgcqhkjOPQIBBggqhkjO\n"
    "PQMBBwNCAAQyh/dmJ1QgtNM6h5seYJXHIs4FyuG7hwkuqYwYYOHxBgNZVGAzXtHB\n"
    "aTEJTVzWHddULWIEbfNqjaf4HrjfhVI7o28wbTAdBgNVHQ4EFgQUDMDbK0/rSPqH\n"
    "Uejn/NugsbbnPZowHwYDVR0jBBgwFoAUDMDbK0/rSPqHUejn/NugsbbnPZowDwYD\n"
    "VR0TAQH/BAUwAwEB/zAaBgNVHREEEzARgglsb2NhbGhvc3SHBH8AAAEwCgYIKoZI\n"
    "zj0EAwIDRwAwRAIgHTl6rP+KqVSHLZBctJFENf8SUR/fl9jWy1qlzpEmhPcCIHV1\n"
    "o/MDu3KFPEfFRMPShd9SgVZDEnDr/qf4ygUdMBCb\n"
    "-----END CERTIFICATE-----\n";

uint8_t byteAt(long offset)
{
    return (offset * 7 + offset / 251) & 0xFF;
}

// `port` 0 takes any free port. Returns -1 if this user may not have the port.
int listenOnLoopback(unsigned short &port)
{
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    int reuse = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));
    sockaddr_in addr = {};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    socklen_t addr_len = sizeof(addr);
    if (bind(fd, reinterpret_cast<sockaddr *>(&addr), addr_len) != 0 || listen(fd, 1) != 0)
    {
        close(fd);
        return -1;
    }
    getsockname(fd, reinterpret_cast<sockaddr *>(&addr), &addr_len);
    port = ntohs(addr.sin_port);
    return fd;
}

// The certificate and settings of the server's TLS sessions.
class ServerIdentity
{
public:
    mbedtls_ssl_config config;

    ServerIdentity()
    {
#if MBEDTLS_VERSION_NUMBER >= 0x03000000 && defined(MBEDTLS_PSA_CRYPTO_C)
        psa_crypto_init();
#endif
        mbedtls_ssl_config_init(&config);
        mbedtls_x509_crt_init(&_cert);
        mbedtls_pk_init(&_key);
        mbedtls_entropy_init(&_entropy);
        mbedtls_ctr_drbg_init(&_random);
        REQUIRE(mbedtls_ctr_drbg_seed(&_random, mbedtls_entropy_func, &_entropy, nullptr, 0) == 0);

        auto *cert = reinterpret_cast<const unsigned char *>(SERVER_CERT.c_str());
        auto *key = reinterpret_cast<const unsigned char *>(SERVER_KEY.c_str());
        REQUIRE(mbedtls_x509_crt_parse(&_cert, cert, SERVER_CERT.size() + 1) == 0);
#if MBEDTLS_VERSION_NUMBER >= 0x03000000
        REQUIRE(mbedtls_pk_parse_key(&_key, key, SERVER_KEY.size() + 1, nullptr, 0,
                                     mbedtls_ctr_drbg_random, &_random) == 0);
#else
        REQUIRE(mbedtls_pk_parse_key(&_key, key, SERVER_KEY.size() + 1, nullptr, 0) == 0);
#endif
        REQUIRE(mbedtls_ssl_config_defaults(&config, MBEDTLS_SSL_IS_SERVER,
                                            MBEDTLS_SSL_TRANSPORT_STREAM,
                                            MBEDTLS_SSL_PRESET_DEFAULT) == 0);
        mbedtls_ssl_conf_rng(&config, mbedtls_ctr_drbg_random, &_random);
        REQUIRE(mbedtls_ssl_conf_own_cert(&config, &_cert, &_key) == 0);
    }

    ~ServerIdentity()
    {
        mbedtls_ssl_config_free(&config);
        mbedtls_x509_crt_free(&_cert);
        mbedtls_pk_free(&_key);
        mbedtls_ctr_drbg_free(&_random);
        mbedtls_entropy_free(&_entropy);
    }

private:
    mbedtls_x509_crt _cert;
    mbedtls_pk_context _key;
    mbedtls_entropy_context _entropy;
    mbedtls_ctr_drbg_context _random;
};

// The server's end of one connection, in clear text until secure().
class Peer
{
public:
    Peer(int listener, const ServerIdentity &identity)
        : _fd(accept(listener, nullptr, nullptr)), _identity(identity)
    {
        timeval limit = {10, 0}; // a client that stops talking must not block the test
        setsockopt(_fd, SOL_SOCKET, SO_RCVTIMEO, &limit, sizeof(limit));
        mbedtls_ssl_init(&_ssl);
    }

    ~Peer()
    {
        if (_is_secure)
            mbedtls_ssl_close_notify(&_ssl);
        mbedtls_ssl_free(&_ssl);
        close(_fd);
    }

    bool isSecure() const { return _is_secure; }

    void secure()
    {
        mbedtls_ssl_setup(&_ssl, &_identity.config);
        mbedtls_ssl_set_bio(&_ssl, &_fd, sendTo, receiveFrom, nullptr);
        _is_secure = mbedtls_ssl_handshake(&_ssl) == 0;
    }

    int read(uint8_t *buf, size_t size)
    {
        if (!_is_secure)
            return static_cast<int>(recv(_fd, buf, size, 0));
        return mbedtls_ssl_read(&_ssl, buf, size);
    }

    void write(const std::string &text)
    {
        for (size_t sent = 0; sent < text.size();)
        {
            auto *next = reinterpret_cast<const uint8_t *>(text.data()) + sent;
            int count = _is_secure ? mbedtls_ssl_write(&_ssl, next, text.size() - sent)
                                   : static_cast<int>(send(_fd, next, text.size() - sent, 0));
            if (count <= 0)
                return;
            sent += count;
        }
    }

private:
    int _fd;
    const ServerIdentity &_identity;
    mbedtls_ssl_context _ssl;
    bool _is_secure = false;

    static int sendTo(void *fd, const unsigned char *buf, size_t size)
    {
        return static_cast<int>(send(*static_cast<int *>(fd), buf, size, MSG_NOSIGNAL));
    }
    static int receiveFrom(void *fd, unsigned char *buf, size_t size)
    {
        return static_cast<int>(recv(*static_cast<int *>(fd), buf, size, 0));
    }
};

// An FTP server that takes one login, with TLS. `refused` is a command it does not know.
class Server
{
public:
    unsigned short port;
    std::vector<std::string> clear_commands;      // what came before TLS started
    std::vector<std::string> commands;            // what came over TLS
    std::string uploaded;
    bool upload_ended = false;                    // with a close_notify, so nothing is missing
    std::chrono::milliseconds slow{0};            // before it takes an upload

    explicit Server(const std::string &refused = "", unsigned short wanted_port = 0)
        : port(wanted_port), _refused(refused), _control_listener(listenOnLoopback(port)),
          _data_listener(listenOnLoopback(_data_port))
    {
        if (_control_listener >= 0)
            _thread = std::thread([this] { serve(); });
    }

    ~Server()
    {
        finish();
        close(_control_listener);
        close(_data_listener);
    }

    bool isListening() const { return _control_listener >= 0; }

    // Wait for the client to be gone; what it did can be looked at afterwards.
    void finish()
    {
        if (_thread.joinable())
            _thread.join();
    }

private:
    std::string _refused;
    unsigned short _data_port = 0;
    int _control_listener, _data_listener;
    ServerIdentity _identity;
    std::thread _thread;

    void serve()
    {
        Peer control(_control_listener, _identity);
        if (port == FTPS_IMPLICIT_PORT)
            control.secure();
        control.write("220 ready\r\n");

        std::string line;
        for (uint8_t next; control.read(&next, 1) == 1;)
        {
            if (next != '\n')
            {
                line += static_cast<char>(next);
                continue;
            }
            answer(control, line.substr(0, line.size() - 1));
            line.clear();
        }
    }

    void answer(Peer &control, const std::string &line)
    {
        (control.isSecure() ? commands : clear_commands).push_back(line);
        std::string command = line.substr(0, 4);

        if (command == _refused)
            control.write("502 not implemented\r\n");
        else if (command == "AUTH")
        {
            control.write("234 go ahead\r\n");
            control.secure();
        }
        else if (command == "USER")
            control.write("331 password\r\n");
        else if (command == "PASS")
            control.write("230 logged in\r\n");
        else if (command == "EPSV")
            control.write("229 ok (|||" + std::to_string(_data_port) + "|)\r\n");
        else if (command == "RETR" || command == "LIST" || command == "STOR")
            transfer(control, command);
        else
            control.write("200 ok\r\n");
    }

    void transfer(Peer &control, const std::string &command)
    {
        control.write("150 here it comes\r\n");
        {
            Peer data(_data_listener, _identity);
            data.secure();
            if (command == "STOR")
                takeUpload(data);
            else if (command == "LIST")
                data.write("-rw-r--r-- 1 owner group 1234 Jan 01 2020 game.atr\r\n");
            else
                sendFile(data);
        }
        control.write("226 done\r\n");
    }

    static void sendFile(Peer &data)
    {
        std::string content(FILE_SIZE, 0);
        for (long i = 0; i < FILE_SIZE; i++)
            content[i] = static_cast<char>(byteAt(i));
        data.write(content);
    }

    void takeUpload(Peer &data)
    {
        std::this_thread::sleep_for(slow);
        uint8_t buf[4096];
        int count;
        while ((count = data.read(buf, sizeof(buf))) > 0)
            uploaded.append(reinterpret_cast<char *>(buf), count);
        upload_ended = count == MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY;
    }
};

fujiError_t loginTo(fnFTP &ftp, const Server &server, const std::string &query = "?verify=0")
{
    ftp.set_security(PeoplesUrlParser("FTPS://127.0.0.1/" + query));
    return ftp.login("user", "password", "127.0.0.1", server.port);
}
} // namespace

TEST_CASE("nothing but the request for TLS goes in clear text")
{
    Server server;
    {
        fnFTP ftp;
        REQUIRE(loginTo(ftp, server) == FUJI_ERROR::NONE);
        CHECK(ftp.control_connected());
    }
    server.finish();
    CHECK(server.clear_commands == std::vector<std::string>{"AUTH TLS"});
    CHECK(server.commands
          == std::vector<std::string>{"USER user", "PASS password", "PBSZ 0", "PROT P", "TYPE I"});
}

TEST_CASE("TLS starts at once on the implicit port")
{
    Server server("", FTPS_IMPLICIT_PORT);
    if (!server.isListening())
    {
        MESSAGE("port 990 is not available, not tested");
        return;
    }
    {
        fnFTP ftp;
        CHECK(loginTo(ftp, server) == FUJI_ERROR::NONE);
    }
    server.finish();
    CHECK(server.clear_commands.empty());
    CHECK(server.commands.size() == 5);
}

TEST_CASE("a certificate that nobody signed is refused, before the password goes out")
{
    Server server;
    {
        fnFTP ftp;
        CHECK(loginTo(ftp, server, "") != FUJI_ERROR::NONE);
        CHECK_FALSE(ftp.control_connected());
    }
    server.finish();
    CHECK(server.clear_commands == std::vector<std::string>{"AUTH TLS"});
    CHECK(server.commands.empty());
}

TEST_CASE("a server without TLS gets no password")
{
    Server server("AUTH");
    {
        fnFTP ftp;
        CHECK(loginTo(ftp, server) != FUJI_ERROR::NONE);
        CHECK_FALSE(ftp.control_connected());
    }
    server.finish();
    CHECK(server.clear_commands == std::vector<std::string>{"AUTH TLS"});
}

TEST_CASE("a server that sends files in clear text is refused")
{
    Server server("PROT");
    fnFTP ftp;
    CHECK(loginTo(ftp, server) != FUJI_ERROR::NONE);
    CHECK_FALSE(ftp.control_connected());
}

TEST_CASE("a download over TLS is complete, and read no faster than it is used")
{
    Server server;
    fnFTP ftp;
    REQUIRE(loginTo(ftp, server) == FUJI_ERROR::NONE);
    REQUIRE(ftp.open_file("/file", false) == FUJI_ERROR::NONE);

    long offset = 0;
    long wrong = 0;
    int most_ahead = 0;
    std::vector<uint8_t> buf(1000);
    while (ftp.data_connected() != FUJI_ERROR::NONE || ftp.data_available() > 0)
    {
        int ahead = ftp.data_available();
        if (ahead == 0)
            continue;
        most_ahead = std::max(most_ahead, ahead);
        int count = std::min<int>(ahead, buf.size());
        REQUIRE(ftp.read_file(buf.data(), count) == FUJI_ERROR::NONE);
        for (int i = 0; i < count; i++)
            wrong += buf[i] != byteAt(offset++);
    }
    CHECK(offset == FILE_SIZE);
    CHECK(wrong == 0);
    CHECK(most_ahead < 100000);
    CHECK(ftp.status() == 226);
}

TEST_CASE("an upload over TLS to a slow server is complete")
{
    Server server;
    server.slow = std::chrono::milliseconds(300);
    {
        fnFTP ftp;
        REQUIRE(loginTo(ftp, server) == FUJI_ERROR::NONE);
        REQUIRE(ftp.open_file("/file", true) == FUJI_ERROR::NONE);
        std::vector<uint8_t> buf(50000);
        for (long offset = 0; offset < FILE_SIZE;)
        {
            for (uint8_t &next : buf)
                next = byteAt(offset++);
            REQUIRE(ftp.write_file(buf.data(), buf.size()) == FUJI_ERROR::NONE);
        }
        CHECK(ftp.close() == FUJI_ERROR::NONE);
        CHECK(ftp.status() == 226);
    }
    server.finish();
    REQUIRE(server.uploaded.size() == FILE_SIZE);
    long wrong = 0;
    for (long i = 0; i < FILE_SIZE; i++)
        wrong += static_cast<uint8_t>(server.uploaded[i]) != byteAt(i);
    CHECK(wrong == 0);
    CHECK(server.upload_ended);
}

TEST_CASE("the login survives a listing over TLS")
{
    Server server;
    fnFTP ftp;
    REQUIRE(loginTo(ftp, server) == FUJI_ERROR::NONE);
    for (int i = 0; i < 2; i++)
    {
        REQUIRE(ftp.open_directory("/", "") == FUJI_ERROR::NONE);
        std::string name;
        long size = 0;
        bool is_dir = true;
        REQUIRE(ftp.read_directory(name, size, is_dir) == FUJI_ERROR::NONE);
        CHECK(name == "game.atr");
        CHECK(size == 1234);
        CHECK_FALSE(is_dir);
    }
}
