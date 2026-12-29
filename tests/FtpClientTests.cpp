#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <chrono>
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
class Server
{
public:
    unsigned short port = 0;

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
            line.clear();
            if (command == "USER")
                reply(control, "331 password");
            else if (command == "PASS")
                reply(control, "230 logged in");
            else if (command == "EPSV")
                reply(control, "229 ok (|||" + std::to_string(data_port) + "|)");
            else if (command == "RETR")
            {
                reply(control, "150 sending");
                int data = accept(data_listener, nullptr, nullptr);
                send(data, "half", 4, 0);
                close(data);
                if (ending.empty())
                    break;
                reply(control, ending);
            }
            else
                reply(control, "200 ok");
        }
        close(control);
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
