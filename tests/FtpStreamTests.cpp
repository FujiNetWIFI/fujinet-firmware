#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <chrono>
#include <string>
#include <thread>
#include <vector>

#include "FtpTestServer.h"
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

std::string rightFile()
{
    std::string content(FILE_SIZE, '\0');
    for (long idx = 0; idx < FILE_SIZE; idx++)
        content[idx] = static_cast<char>(byteAt(idx));
    return content;
}

std::unique_ptr<FileHandlerFTP> openStream(FtpTestServer &server)
{
    auto ftp = std::make_unique<fnFTP>();
    REQUIRE(ftp->login("user", "password", "127.0.0.1", server.port) == FUJI_ERROR::NONE);
    return std::unique_ptr<FileHandlerFTP>(
        FileHandlerFTP::create(std::move(ftp), "/file", FILE_SIZE));
}

std::unique_ptr<FileHandlerFTPUpload> openUpload(FtpTestServer &server)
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
    FtpTestServer server(rightFile());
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
    FtpTestServer server(rightFile());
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
    FtpTestServer server(rightFile());
    server.cut_at = 100000;
    auto file = openStream(server);
    REQUIRE(file != nullptr);
    CHECK(readRight(*file, FILE_SIZE) == FILE_SIZE);
    CHECK(server.transfers == 2);
}

TEST_CASE("a file stays readable after the server ends an idle login")
{
    FtpTestServer server(rightFile());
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
    FtpTestServer server(rightFile());
    server.knows_rest = false;
    CHECK(openStream(server) == nullptr);
}

TEST_CASE("a transfer the server stops sending goes on where it stopped")
{
    FtpTestServer server(rightFile());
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
    FtpTestServer server(rightFile());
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
    FtpTestServer server(rightFile());
    auto file = openUpload(server);
    REQUIRE(file != nullptr);

    std::string content = rightFile();
    CHECK(file->write(content.data(), 1, 532) == 532);
    CHECK(file->write(content.data() + 532, 4, 25) == 25);
    CHECK(file->write(content.data() + 632, 1, FILE_SIZE - 632) == FILE_SIZE - 632);
    CHECK(file->tell() == FILE_SIZE);
    CHECK(file->close(false) == 0);
    CHECK(server.uploaded == content);
}

TEST_CASE("an empty upload makes an empty file")
{
    FtpTestServer server(rightFile());
    auto file = openUpload(server);
    REQUIRE(file != nullptr);
    CHECK(file->close(false) == 0);
    CHECK(server.uploaded.empty());
}

TEST_CASE("an upload fills what a seek skips with zeros and cannot go back")
{
    FtpTestServer server(rightFile());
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
    FtpTestServer server(rightFile());
    server.stor_reply = "553 not allowed";
    CHECK(openUpload(server) == nullptr);
}

TEST_CASE("an upload the server cannot store fails when it is closed")
{
    FtpTestServer server(rightFile());
    server.stored_reply = "452 disk full";
    auto file = openUpload(server);
    REQUIRE(file != nullptr);
    CHECK(file->write("data", 1, 4) == 4);
    CHECK(file->close(false) != 0);
}

TEST_CASE("an upload the server breaks off fails, whatever it replies")
{
    FtpTestServer server(rightFile());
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
