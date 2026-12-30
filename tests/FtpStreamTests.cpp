#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <string>
#include <thread>
#include <vector>

#include "fnFileCache.h"
#include "fnFileFTP.h"
#include "fnFileMem.h"
#include "fnFsFTP.h"
#include "fnSystem.h"

SystemManager fnSystem;
SystemManager::SystemManager() {}
int speedup = 1; // makes waits for FTP_TIMEOUT shorter
void SystemManager::delay(uint32_t ms)
{
    std::this_thread::sleep_for(std::chrono::microseconds(ms * 1000 / speedup));
}
uint64_t SystemManager::millis()
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}

// utils.cpp's speech helper is never called here; the stub keeps SAM out of the link.
int sam(int argc, char **argv) { return 0; }

// A cache that keeps nothing once the file is closed
FileHandler *FileCache::open(const char *host, const char *path, const char *mode) { return nullptr; }
fc_handle *FileCache::create(const char *host, const char *path, int threshold, int max_size)
{
    fc_handle *cached = new fc_handle();
    cached->fh = new FileHandlerMem();
    return cached;
}
size_t FileCache::write(fc_handle *cached, const void *data, size_t len)
{
    return cached->fh->write(data, 1, len);
}
FileHandler *FileCache::reopen(fc_handle *cached, const char *mode)
{
    FileHandler *file = cached->fh;
    delete cached;
    file->seek(0, SEEK_SET);
    return file;
}
void FileCache::remove(fc_handle *cached) { reopen(cached, nullptr)->close(); }
void FileCache::discard(const char *host, const char *path) {}

namespace
{
constexpr long FILE_SIZE = 300000;

uint8_t byteAt(long offset)
{
    return (offset * 7 + offset / 251) & 0xFF;
}

int listenOnLoopback(unsigned short &port)
{
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in addr = {};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    socklen_t addr_len = sizeof(addr);
    REQUIRE(bind(fd, reinterpret_cast<sockaddr *>(&addr), addr_len) == 0);
    REQUIRE(listen(fd, 4) == 0);
    getsockname(fd, reinterpret_cast<sockaddr *>(&addr), &addr_len);
    port = ntohs(addr.sin_port);
    return fd;
}

// Serves one file of FILE_SIZE bytes and takes uploads, one login after the other.
class Server
{
public:
    unsigned short port = 0;
    bool knows_rest = true;
    long cut_at = -1;                   // the first transfer to get here is broken off
    long stall_at = -1;                 // the first transfer to get here stops, but stays open
    bool silent = false;                // and gets no closing reply either
    std::atomic<bool> hang_up{false};   // drop the login once it is idle
    std::atomic<int> logins{0};
    std::atomic<int> transfers{0};
    std::string stor_reply = "150 send it";
    std::string stored_reply = "226 done";
    size_t take = SIZE_MAX;             // an upload is broken off after this much
    std::string uploaded;               // complete once the upload is closed

    Server()
    {
        control_listener = listenOnLoopback(port);
        data_listener = listenOnLoopback(data_port);
        thread = std::thread([this] { run(); });
    }

    ~Server()
    {
        shutdown(control_listener, SHUT_RDWR);
        thread.join();
        close(control_listener);
        close(data_listener);
    }

private:
    int control_listener, data_listener;
    unsigned short data_port = 0;
    std::thread thread;

    void run()
    {
        for (int control; (control = accept(control_listener, nullptr, nullptr)) >= 0;)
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
        long offset = 0;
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
            if (command == "USER")
                reply(control, "331 password");
            else if (command == "PASS")
                reply(control, "230 logged in");
            else if (command == "EPSV")
                reply(control, "229 ok (|||" + std::to_string(data_port) + "|)");
            else if (command == "REST" && !knows_rest)
                reply(control, "502 not implemented");
            else if (command == "REST")
            {
                offset = std::stol(line.substr(5));
                reply(control, "350 restarting");
            }
            else if (command == "RETR")
            {
                reply(control, "150 sending");
                bool stalls = stall_at >= 0;
                bool sent = sendFile(offset);
                if (stalls && silent)
                    return waitForHangUp(control);
                reply(control, sent ? "226 done" : "426 transfer aborted");
                offset = 0;
            }
            else if (command == "STOR")
            {
                reply(control, stor_reply);
                int data = accept(data_listener, nullptr, nullptr);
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

    bool sendFile(long offset)
    {
        transfers++;
        int data = accept(data_listener, nullptr, nullptr);
        bool sent = true;
        while (sent && offset < FILE_SIZE)
        {
            uint8_t block[1000];
            long len = std::min<long>(sizeof(block), FILE_SIZE - offset);
            if (cut_at >= 0 && offset + len > cut_at)
            {
                cut_at = -1;
                sent = false;
                break;
            }
            if (stall_at >= 0 && offset + len > stall_at)
            {
                stall_at = -1;
                sent = false;
                waitForHangUp(data);
                break;
            }
            for (long idx = 0; idx < len; idx++)
                block[idx] = byteAt(offset + idx);
            sent = send(data, block, len, MSG_NOSIGNAL) == len;
            offset += len;
        }
        close(data);
        return sent;
    }

    void takeFile(int data)
    {
        char block[1000];
        uploaded.clear();
        for (ssize_t got; uploaded.size() < take && (got = recv(data, block, sizeof(block), 0)) > 0;)
            uploaded.append(block, got);
        shutdown(data, SHUT_RDWR);
    }

    static void waitForHangUp(int fd)
    {
        char byte;
        for (ssize_t got; (got = recv(fd, &byte, 1, 0)) != 0;)
            if (got < 0 && errno != EAGAIN)
                return;
    }

    static void reply(int fd, const std::string &text)
    {
        std::string line = text + "\r\n";
        send(fd, line.data(), line.size(), MSG_NOSIGNAL);
    }
};

std::unique_ptr<FileHandlerFTP> openStream(Server &server)
{
    auto ftp = std::make_unique<fnFTP>();
    REQUIRE(ftp->login("user", "password", "127.0.0.1", server.port) == FUJI_ERROR::NONE);
    return std::unique_ptr<FileHandlerFTP>(
        FileHandlerFTP::create(std::move(ftp), "/file", FILE_SIZE));
}

std::unique_ptr<FileHandlerFTPUpload> openUpload(Server &server)
{
    auto ftp = std::make_unique<fnFTP>();
    REQUIRE(ftp->login("user", "password", "127.0.0.1", server.port) == FUJI_ERROR::NONE);
    return std::unique_ptr<FileHandlerFTPUpload>(FileHandlerFTPUpload::create(std::move(ftp), "/new"));
}

// Number of right bytes read from the current position on
long readRight(FileHandler &file, long len)
{
    long start = file.tell();
    std::vector<uint8_t> buf(len);
    long got = file.read(buf.data(), 1, len);
    for (long idx = 0; idx < got; idx++)
        if (buf[idx] != byteAt(start + idx))
            return idx;
    return got;
}
} // namespace

TEST_CASE("a file is read to its end in one transfer")
{
    Server server;
    auto file = openStream(server);
    REQUIRE(file != nullptr);
    CHECK(server.transfers == 0);

    CHECK(file->seek(0, SEEK_END) == 0);
    CHECK(file->tell() == FILE_SIZE);
    CHECK(file->seek(0, SEEK_SET) == 0);
    CHECK(server.transfers == 0);

    long total = 0;
    for (long got; (got = readRight(*file, 532)) > 0;)
        total += got;
    CHECK(total == FILE_SIZE);
    CHECK(file->eof() != 0);
    CHECK(server.transfers == 1);
}

TEST_CASE("seeks read the right bytes and start a transfer only when far away")
{
    Server server;
    auto file = openStream(server);
    REQUIRE(file != nullptr);

    CHECK(readRight(*file, 1000) == 1000);
    file->seek(10, SEEK_SET);
    CHECK(readRight(*file, 100) == 100);
    file->seek(50000, SEEK_CUR);
    CHECK(readRight(*file, 100) == 100);
    CHECK(server.transfers == 1);

    file->seek(-128, SEEK_END);
    CHECK(readRight(*file, 256) == 128);
    CHECK(server.transfers == 2);
    file->seek(0, SEEK_SET);
    CHECK(readRight(*file, 70000) == 70000);
    CHECK(server.transfers == 3);
}

TEST_CASE("a transfer the server breaks off goes on where it stopped")
{
    Server server;
    server.cut_at = 100000;
    auto file = openStream(server);
    REQUIRE(file != nullptr);
    CHECK(readRight(*file, FILE_SIZE) == FILE_SIZE);
    CHECK(server.transfers == 2);
}

TEST_CASE("a file stays readable after the server ends an idle login")
{
    Server server;
    auto file = openStream(server);
    REQUIRE(file != nullptr);
    file->seek(-128, SEEK_END);
    CHECK(readRight(*file, 128) == 128);

    server.hang_up = true;
    while (server.hang_up)
        fnSystem.delay(10);
    fnSystem.delay(50);

    file->seek(0, SEEK_SET);
    CHECK(readRight(*file, 1000) == 1000);
    CHECK(server.logins == 2);
}

TEST_CASE("a server without REST is refused")
{
    Server server;
    server.knows_rest = false;
    CHECK(openStream(server) == nullptr);
}

TEST_CASE("a transfer the server stops sending goes on where it stopped")
{
    Server server;
    server.stall_at = 100000;
    SUBCASE("with a closing reply") { server.silent = false; }
    SUBCASE("without one") { server.silent = true; }
    auto file = openStream(server);
    REQUIRE(file != nullptr);
    speedup = 50;
    CHECK(readRight(*file, FILE_SIZE) == FILE_SIZE);
    speedup = 1;
    CHECK(server.transfers == 2);
}

// The server does not tell the size, so the file is downloaded before it opens
TEST_CASE("a download the server stops sending fails, and the next one works")
{
    Server server;
    server.stall_at = 100000;
    SUBCASE("with a closing reply") { server.silent = false; }
    SUBCASE("without one") { server.silent = true; }
    FileSystemFTP ftp;
    REQUIRE(ftp.start(("ftp://127.0.0.1:" + std::to_string(server.port) + "/").c_str()).is_success());

    speedup = 50;
    CHECK(ftp.filehandler_open("/file", "r") == nullptr);
    speedup = 1;

    FileHandler *file = ftp.filehandler_open("/file", "r");
    REQUIRE(file != nullptr);
    CHECK(readRight(*file, FILE_SIZE + 1) == FILE_SIZE);
    file->close();
}

TEST_CASE("an upload arrives whole")
{
    Server server;
    auto file = openUpload(server);
    REQUIRE(file != nullptr);

    std::string content;
    for (long idx = 0; idx < FILE_SIZE; idx++)
        content += static_cast<char>(byteAt(idx));
    CHECK(file->write(content.data(), 1, 532) == 532);
    CHECK(file->write(content.data() + 532, 4, 25) == 25);
    CHECK(file->write(content.data() + 632, 1, FILE_SIZE - 632) == FILE_SIZE - 632);
    CHECK(file->tell() == FILE_SIZE);
    CHECK(file->close(false) == 0);
    CHECK(server.uploaded == content);
}

TEST_CASE("an empty upload makes an empty file")
{
    Server server;
    auto file = openUpload(server);
    REQUIRE(file != nullptr);
    CHECK(file->close(false) == 0);
    CHECK(server.uploaded.empty());
}

TEST_CASE("an upload fills what a seek skips with zeros and cannot go back")
{
    Server server;
    auto file = openUpload(server);
    REQUIRE(file != nullptr);
    CHECK(file->write("start", 1, 5) == 5);
    CHECK(file->seek(2000, SEEK_SET) == 0);
    CHECK(file->write("end", 1, 3) == 3);

    // Asking for the size moves the position there and back
    CHECK(file->seek(0, SEEK_END) == 0);
    CHECK(file->tell() == 2003);
    SUBCASE("moving alone does no harm")
    {
        CHECK(file->seek(0, SEEK_SET) == 0);
        CHECK(file->close(false) == 0);
        CHECK(server.uploaded == "start" + std::string(1995, '\0') + "end");
    }
    SUBCASE("writing over what was sent fails")
    {
        CHECK(file->seek(0, SEEK_SET) == 0);
        CHECK(file->write("x", 1, 1) == 0);
        CHECK(file->close(false) != 0);
    }
}

TEST_CASE("an upload the server refuses does not open")
{
    Server server;
    server.stor_reply = "553 not allowed";
    CHECK(openUpload(server) == nullptr);
}

TEST_CASE("an upload the server cannot store fails when it is closed")
{
    Server server;
    server.stored_reply = "452 disk full";
    auto file = openUpload(server);
    REQUIRE(file != nullptr);
    CHECK(file->write("data", 1, 4) == 4);
    CHECK(file->close(false) != 0);
}

TEST_CASE("an upload the server breaks off fails, whatever it replies")
{
    Server server;
    server.take = 50000;
    SUBCASE("with an error") { server.stored_reply = "426 aborted"; }
    SUBCASE("as if all was well") { server.stored_reply = "226 done"; }
    auto file = openUpload(server);
    REQUIRE(file != nullptr);
    std::vector<uint8_t> block(1000);
    size_t written = 0;
    for (int idx = 0; idx < 20000 && file->write(block.data(), 1, block.size()) == block.size(); idx++)
        written += block.size();
    CHECK(written < 20000 * block.size());
    CHECK(file->close(false) != 0);
}
