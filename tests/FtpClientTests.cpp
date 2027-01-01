#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <chrono>
#include <string>
#include <thread>

#include "FtpTestServer.h"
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
// Downloads from a server that ends with `ending`; true if the client saw the transfer end.
bool transferEnds(const std::string &ending, int &status)
{
    FtpTestServer server("half");
    server.sent_reply = ending;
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
    FtpTestServer server("half");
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
    FtpTestServer server("half");
    server.knows_passive = false;
    fnFTP ftp;
    REQUIRE(ftp.login("user", "password", "127.0.0.1", server.port) == FUJI_ERROR::NONE);
    REQUIRE(ftp.open_file("/file", true) == FUJI_ERROR::NONE);

    uint8_t content[] = {'d', 'a', 't', 'a'};
    CHECK(ftp.write_file(content, sizeof(content)) == FUJI_ERROR::NONE);
    CHECK(ftp.close() == FUJI_ERROR::NONE);
    CHECK(server.uploaded == "data");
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
