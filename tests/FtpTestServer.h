#ifndef FTP_TEST_SERVER_H
#define FTP_TEST_SERVER_H

#include <doctest/doctest.h>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <string>
#include <thread>
#include <utility>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#include "global_types.h"

inline int listenOnLoopback(unsigned short &port)
{
    int listener = socket(AF_INET, SOCK_STREAM, 0);
    REQUIRE(listener >= 0);
    sockaddr_in addr = {};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    socklen_t addr_len = sizeof(addr);
    REQUIRE(bind(listener, reinterpret_cast<sockaddr *>(&addr), addr_len) == 0);
    REQUIRE(listen(listener, 4) == 0);
    REQUIRE(getsockname(listener, reinterpret_cast<sockaddr *>(&addr), &addr_len) == 0);
    port = ntohs(addr.sin_port);
    return listener;
}

// Serves one file and takes uploads, one login after the other.
// Set what it should do differently before the client logs in.
class FtpTestServer
{
public:
    unsigned short port = 0;
    bool knows_rest = true;
    bool knows_passive = true;          // if not, it connects to the client
    long cut_at = -1;                   // the first transfer to get here is broken off
    long stall_at = -1;                 // the first transfer to get here stops, but stays open
    bool silent = false;                // and gets no closing reply either
    std::atomic<bool> hang_up{false};   // drop the login once it is idle
    std::atomic<int> logins{0};
    std::atomic<int> transfers{0};
    std::string sent_reply = "226 done"; // if empty, it hangs up without a word
    std::string stor_reply = "150 send it";
    std::string stored_reply = "226 done";
    size_t take = SIZE_MAX;             // an upload is broken off after this much
    std::string uploaded;               // complete once the upload is closed

    explicit FtpTestServer(std::string file) : _file(std::move(file))
    {
        _control_listener = listenOnLoopback(port);
        _data_listener = listenOnLoopback(_data_port);
        _thread = std::thread([this] { run(); });
    }

    ~FtpTestServer()
    {
        shutdown(_control_listener, SHUT_RDWR);
        _thread.join();
        close(_control_listener);
        close(_data_listener);
    }

private:
    const std::string _file;
    int _control_listener = -1;
    int _data_listener = -1;
    unsigned short _data_port = 0;
    unsigned short _client_port = 0;
    std::thread _thread;

    void run()
    {
        for (int control; (control = accept(_control_listener, nullptr, nullptr)) >= 0;)
        {
            logins++;
            serve(control);
            close(control);
        }
    }

    void serve(int control)
    {
        timeval poll = {0, 20000};
        setsockopt(control, SOL_SOCKET, SO_RCVTIMEO, &poll, sizeof(poll));
        reply(control, "220 ready");
        std::string line;
        size_t offset = 0;
        while (true)
        {
            char next;
            ssize_t got = recv(control, &next, 1, 0);
            if (got == 0 || (got < 0 && errno != EAGAIN))
                return;
            if (got < 0)
            {
                if (!hang_up.exchange(false))
                    continue;
                reply(control, "421 idle for too long");
                return;
            }
            if (next != '\n')
            {
                line += next;
                continue;
            }
            std::string command = line.substr(0, 4);
            unsigned int port_high = 0, port_low = 0;
            if (sscanf(line.c_str(), "PORT 127,0,0,1,%u,%u", &port_high, &port_low) == 2)
                _client_port = port_high * 256 + port_low;
            if (command == "USER")
                reply(control, "331 password");
            else if (command == "PASS")
                reply(control, "230 logged in");
            else if (!knows_passive && (command == "EPSV" || command == "PASV"))
                reply(control, "502 not supported");
            else if (command == "EPSV")
                reply(control, "229 ok (|||" + std::to_string(_data_port) + "|)");
            else if (command == "REST" && !knows_rest)
                reply(control, "502 not implemented");
            else if (command == "REST")
            {
                offset = std::stoul(line.substr(5));
                reply(control, "350 restarting");
            }
            else if (command == "RETR")
            {
                reply(control, "150 sending");
                bool stalls = stall_at >= 0;
                success_is_true sent = sendFile(offset);
                if (stalls && silent)
                    return waitForHangUp(control);
                if (sent.is_success() && sent_reply.empty())
                    return;
                reply(control, sent.is_success() ? sent_reply : "426 transfer aborted");
                offset = 0;
            }
            else if (command == "STOR")
            {
                reply(control, stor_reply);
                int data = openData();
                if (stor_reply[0] == '1')
                {
                    takeFile(data);
                    reply(control, stored_reply);
                }
                close(data);
            }
            else
                reply(control, "200 ok");
            line.clear();
        }
    }

    int openData()
    {
        return knows_passive ? accept(_data_listener, nullptr, nullptr) : connectToClient();
    }

    int connectToClient()
    {
        int data = socket(AF_INET, SOCK_STREAM, 0);
        sockaddr_in addr = {};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        addr.sin_port = htons(_client_port);
        if (connect(data, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) == 0)
            return data;
        close(data);
        return -1;
    }

    // Whether a transfer that got to `offset` reached `limit`, which counts only once.
    static bool reached(long &limit, size_t offset)
    {
        if (limit < 0 || offset <= static_cast<size_t>(limit))
            return false;
        limit = -1;
        return true;
    }

    success_is_true sendFile(size_t offset)
    {
        transfers++;
        int data = openData();
        bool whole = true;
        while (whole && offset < _file.size())
        {
            size_t len = std::min<size_t>(1000, _file.size() - offset);
            if (reached(cut_at, offset + len))
                whole = false;
            else if (reached(stall_at, offset + len))
            {
                whole = false;
                waitForHangUp(data);
            }
            else
                whole = send(data, _file.data() + offset, len, MSG_NOSIGNAL)
                        == static_cast<ssize_t>(len);
            offset += len;
        }
        close(data);
        RETURN_SUCCESS_IF(whole);
    }

    void takeFile(int data)
    {
        char block[1000];
        uploaded.clear();
        for (ssize_t got; uploaded.size() < take && (got = recv(data, block, sizeof(block), 0)) > 0;)
            uploaded.append(block, got);
        shutdown(data, SHUT_RDWR);
    }

    static void waitForHangUp(int sock)
    {
        char byte;
        for (ssize_t got; (got = recv(sock, &byte, 1, 0)) != 0;)
            if (got < 0 && errno != EAGAIN)
                return;
    }

    static void reply(int sock, const std::string &text)
    {
        std::string line = text + "\r\n";
        send(sock, line.data(), line.size(), MSG_NOSIGNAL);
    }
};

#endif /* FTP_TEST_SERVER_H */
