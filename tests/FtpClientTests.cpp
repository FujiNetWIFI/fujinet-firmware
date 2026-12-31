#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <string>
#include <thread>

#include "fnFTP.h"
#include "fnSystem.h"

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
int listenOnLoopback(unsigned short &port)
{
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in addr = {};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    socklen_t addr_len = sizeof(addr);
    REQUIRE(bind(fd, reinterpret_cast<sockaddr *>(&addr), addr_len) == 0);
    REQUIRE(listen(fd, 1) == 0);
    getsockname(fd, reinterpret_cast<sockaddr *>(&addr), &addr_len);
    port = ntohs(addr.sin_port);
    return fd;
}

// Accepts one login and one RETR: sends "half" as the file, closes the data
// connection, sends `ending` and, with an empty one, hangs up without a word.
// Or one STOR, which it keeps in `stored`.
class Server
{
public:
    unsigned short port = 0;
    std::atomic<bool> knows_passive{true}; // if not, it connects to the client
    std::string stored;                    // complete once STOR has its last reply

    explicit Server(const std::string &ending)
    {
        control_listener = listenOnLoopback(port);
        data_listener = listenOnLoopback(data_port);
        thread = std::thread([this, ending] { serve(ending); });
    }

    ~Server()
    {
        thread.join();
        close(control_listener);
        close(data_listener);
    }

private:
    int control_listener, data_listener;
    unsigned short data_port = 0;
    unsigned short _client_port = 0;
    std::thread thread;

    void serve(const std::string &ending)
    {
        int control = accept(control_listener, nullptr, nullptr);
        reply(control, "220 ready");
        std::string line;
        for (char c; recv(control, &c, 1, 0) == 1;)
        {
            if (c != '\n')
            {
                line += c;
                continue;
            }
            std::string command = line.substr(0, 4);
            unsigned int port_high = 0, port_low = 0;
            if (sscanf(line.c_str(), "PORT 127,0,0,1,%u,%u", &port_high, &port_low) == 2)
                _client_port = port_high * 256 + port_low;
            line.clear();
            if (command == "USER")
                reply(control, "331 password");
            else if (command == "PASS")
                reply(control, "230 logged in");
            else if (!knows_passive && (command == "EPSV" || command == "PASV"))
                reply(control, "502 not supported");
            else if (command == "EPSV")
                reply(control, "229 ok (|||" + std::to_string(data_port) + "|)");
            else if (command == "RETR")
            {
                reply(control, "150 sending");
                int data = openData();
                send(data, "half", 4, 0);
                close(data);
                if (ending.empty())
                    break;
                reply(control, ending);
            }
            else if (command == "STOR")
            {
                reply(control, "150 receiving");
                int data = openData();
                for (char byte; recv(data, &byte, 1, 0) == 1;)
                    stored += byte;
                close(data);
                reply(control, ending);
            }
            else
                reply(control, "200 ok");
        }
        close(control);
    }

    int openData()
    {
        return knows_passive ? accept(data_listener, nullptr, nullptr) : connectToClient();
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

    static void reply(int fd, const std::string &text)
    {
        std::string line = text + "\r\n";
        send(fd, line.data(), line.size(), 0);
    }
};

// Downloads from the server above; true if the client saw the transfer end.
bool transferEnds(const std::string &ending, int &status)
{
    Server server(ending);
    fnFTP ftp;
    REQUIRE(ftp.login("user", "password", "127.0.0.1", server.port) == FUJI_ERROR::NONE);
    REQUIRE(ftp.open_file("/file", false) == FUJI_ERROR::NONE);

    bool ended = false;
    for (int i = 0; i < 300 && !ended; i++)
    {
        ended = ftp.data_available() == 4 && ftp.data_connected() == FUJI_ERROR::NONE;
        fnSystem.delay(10);
    }
    status = ftp.status();
    return ended;
}
} // namespace

TEST_CASE("a finished download ends")
{
    int status = 0;
    CHECK(transferEnds("226 done", status));
    CHECK(status == 226);
}

TEST_CASE("a download the server breaks off ends and keeps the error")
{
    int status = 0;
    CHECK(transferEnds("426 transfer aborted", status));
    CHECK(status == 426);
}

TEST_CASE("a download ends when the server hangs up without a reply")
{
    int status = 0;
    CHECK(transferEnds("", status));
    CHECK(status == 421);
}

TEST_CASE("a download arrives from a server without passive mode")
{
    Server server("226 done");
    server.knows_passive = false;
    fnFTP ftp;
    REQUIRE(ftp.login("user", "password", "127.0.0.1", server.port) == FUJI_ERROR::NONE);
    REQUIRE(ftp.open_file("/file", false) == FUJI_ERROR::NONE);

    for (int tries = 0; tries < 300 && ftp.data_available() < 4; tries++)
        fnSystem.delay(10);
    uint8_t content[4] = {};
    CHECK(ftp.read_file(content, sizeof(content)) == FUJI_ERROR::NONE);
    CHECK(std::string(content, content + sizeof(content)) == "half");
}

TEST_CASE("an upload reaches a server without passive mode")
{
    Server server("226 done");
    server.knows_passive = false;
    fnFTP ftp;
    REQUIRE(ftp.login("user", "password", "127.0.0.1", server.port) == FUJI_ERROR::NONE);
    REQUIRE(ftp.open_file("/file", true) == FUJI_ERROR::NONE);

    uint8_t content[] = {'d', 'a', 't', 'a'};
    CHECK(ftp.write_file(content, sizeof(content)) == FUJI_ERROR::NONE);
    CHECK(ftp.close() == FUJI_ERROR::NONE);
    CHECK(server.stored == "data");
}

TEST_CASE("a listener on port 0 gets a free port each time")
{
    fnTcpServer first, second;
    REQUIRE(first.begin(0) == 1);
    uint16_t first_port = first.port();
    CHECK(first_port != 80); // the constructor's default
    CHECK(second.begin(0) == 1);
    second.stop();

    first.stop();
    REQUIRE(second.begin(first_port) == 1);
    CHECK(first.begin(0) == 1);
}
