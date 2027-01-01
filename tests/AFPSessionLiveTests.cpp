#define DOCTEST_CONFIG_IMPLEMENT
#include <doctest/doctest.h>

#include "AFPClient.h"
#include "AFPFile.h"
#include "AFPSession.h"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <string>
#include <vector>

#ifndef _WIN32
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

// These name a real server.  The file cases touch only the directory
// /fujinet-afp-test-<pid>, which they create on that volume and remove.
static std::string env(const char *name)
{
    const char *value = std::getenv(name);
    return value ? value : "";
}

static const std::string host = env("AFP_TEST_HOST");
static const std::string user = env("AFP_TEST_USER");
static const std::string password = env("AFP_TEST_PASSWORD");
static const std::string volume = env("AFP_TEST_VOLUME");
// Optional second account, for two logins on one server at once.
static const std::string user2 = env("AFP_TEST_USER2");
static const std::string password2 = env("AFP_TEST_PASSWORD2");

// The library starts once in the life of the program, so every case shares this.
static AFPClient client;

int main(int argc, char **argv)
{
    if (host.empty())
    {
        std::puts("skipped: AFP_TEST_HOST is not set");
        return 77;
    }
    doctest::Context context(argc, argv);
    return context.run();
}

TEST_CASE("logs in, attaches the volume and lists it")
{
    AFPSession session(client);
    REQUIRE(session.open(host, 0, user, password, volume).is_success());
    CHECK(session.volume() != nullptr);
    const auto &names = session.volume_names();
    CHECK(std::find(names.begin(), names.end(), volume) != names.end());
}

TEST_CASE("two sessions share one attachment and survive each other closing")
{
    AFPSession first(client), second(client);
    REQUIRE(first.open(host, 0, user, password, volume).is_success());
    REQUIRE(second.open(host, 0, user, password, volume).is_success());
    CHECK(first.volume() == second.volume());
    first.close();
    CHECK(second.volume() != nullptr);
}

TEST_CASE("a session can be opened again after everything was closed")
{
    {
        AFPSession first(client);
        REQUIRE(first.open(host, 0, user, password, volume).is_success());
    }
    AFPSession second(client);
    REQUIRE(second.open(host, 0, user, password, volume).is_success());
    CHECK(second.volume() != nullptr);
}

TEST_CASE("no volume: lists the names and attaches nothing")
{
    AFPSession session(client);
    REQUIRE(session.open(host, 0, user, password, "").is_success());
    CHECK(session.volume() == nullptr);
    CHECK_FALSE(session.volume_names().empty());
}

TEST_CASE("an unknown volume is reported as not found")
{
    AFPSession session(client);
    CHECK(session.open(host, 0, user, password, "no-such-volume-xyz").is_error());
    CHECK(session.error() == -ENOENT);
}

TEST_CASE("a wrong password is reported as access denied")
{
    AFPSession session(client);
    CHECK(session.open(host, 0, user, password + "-wrong", volume).is_error());
    CHECK(session.error() == -EACCES);
}

TEST_CASE("a wrong password is refused even while that user's login is in use")
{
    AFPSession holder(client), intruder(client);
    REQUIRE(holder.open(host, 0, user, password, volume).is_success());
    CHECK(intruder.open(host, 0, user, password + "-wrong", volume).is_error());
    CHECK(intruder.error() == -EACCES);
    CHECK(intruder.volume() == nullptr);
    CHECK(holder.volume() != nullptr);
}

TEST_CASE("a host that does not resolve is reported as unreachable")
{
    AFPSession session(client);
    CHECK(session.open("no-such-host.invalid", 0, user, password, volume).is_error());
    CHECK(session.error() == -EHOSTUNREACH);
}

TEST_CASE("two accounts on one server each get their own login")
{
    if (user2.empty())
    {
        MESSAGE("skipped: AFP_TEST_USER2 is not set");
        return;
    }
    AFPSession first(client), second(client);
    REQUIRE(first.open(host, 0, user, password, volume).is_success());
    REQUIRE(second.open(host, 0, user2, password2, volume).is_success());
    CHECK(first.volume() != nullptr);
    CHECK(second.volume() != nullptr);
    CHECK(first.volume() != second.volume());
    first.close();
    CHECK(second.volume() != nullptr);
}

// Everything the file cases create lives under one directory, new for each
// run so that nothing already on the volume is ever cleared.
#ifdef _WIN32
#include <process.h>
#define getpid _getpid
#endif
static const std::string scratch =
    "/fujinet-afp-test-" + std::to_string(static_cast<long>(getpid()));

// A session with a scratch directory this run created.  It refuses to start
// if the name is taken, and removes only what it made.
struct Scratch
{
    AFPSession session{client};
    Scratch()
    {
        REQUIRE(session.open(host, 0, user, password, volume).is_success());
        REQUIRE(afp_path_mkdir(session, scratch) == 0);
    }
    ~Scratch()
    {
        std::vector<AFPDirEntry> entries;
        if (afp_path_list(session, scratch, entries) != 0)
            return;
        for (const auto &entry : entries)
            if (!entry.is_dir)
                afp_path_remove(session, scratch + "/" + entry.name);
        afp_path_rmdir(session, scratch);
    }
};

TEST_CASE("file: write, read back in pieces, and stat")
{
    Scratch temp;
    const std::string path = scratch + "/data.bin";
    std::string content;
    for (int idx = 0; idx < 1200; idx++)
        content.push_back(static_cast<char>('A' + idx % 26));

    {
        AFPFile file(temp.session);
        REQUIRE(file.open(path, AFPOpenMode::Write).is_success());
        REQUIRE(file.write(content.data(), content.size()) == 1200);
        REQUIRE(file.close().is_success());
    }

    AFPDirEntry entry;
    REQUIRE(afp_path_stat(temp.session, path, entry) == 0);
    CHECK(entry.size == 1200);
    CHECK_FALSE(entry.is_dir);
    // A day either way covers a server with another clock or time zone.
    constexpr time_t DAY = 24 * 60 * 60;
    CHECK(entry.modified > time(nullptr) - DAY);
    CHECK(entry.modified < time(nullptr) + DAY);
    CHECK(entry.created > time(nullptr) - DAY);

    std::vector<AFPDirEntry> listing;
    REQUIRE(afp_path_list(temp.session, scratch, listing) == 0);
    REQUIRE(listing.size() == 1);
    CHECK(listing[0].created == entry.created);
    CHECK(listing[0].modified == entry.modified);

    uint64_t bytes = 0;
    CHECK(afp_volume_free_space(temp.session, bytes) == 0);
    CHECK(bytes > 0);

    AFPFile file(temp.session);
    REQUIRE(file.open(path, AFPOpenMode::Read).is_success());
    CHECK(file.size() == 1200);
    std::string back;
    char buf[512];
    int count;
    while ((count = file.read(buf, sizeof(buf))) > 0)
        back.append(buf, static_cast<size_t>(count));
    CHECK(count == 0);
    CHECK(back == content);
}

TEST_CASE("file: write truncates, append continues, update writes in place")
{
    Scratch temp;
    const std::string path = scratch + "/modes.txt";
    auto put = [&](const std::string &data, AFPOpenMode mode) {
        AFPFile file(temp.session);
        REQUIRE(file.open(path, mode).is_success());
        REQUIRE(file.write(data.data(), data.size()) == static_cast<int>(data.size()));
        REQUIRE(file.close().is_success());
    };
    auto get = [&]() {
        AFPFile file(temp.session);
        REQUIRE(file.open(path, AFPOpenMode::Read).is_success());
        char buf[64];
        int count = file.read(buf, sizeof(buf));
        REQUIRE(count >= 0);
        return std::string(buf, static_cast<size_t>(count));
    };

    put("a long first version", AFPOpenMode::Write);
    put("0123456789", AFPOpenMode::Write);
    CHECK(get() == "0123456789");

    put("abc", AFPOpenMode::Append);
    CHECK(get() == "0123456789abc");

    {
        AFPFile file(temp.session);
        REQUIRE(file.open(path, AFPOpenMode::Update).is_success());
        file.seek(2);
        REQUIRE(file.write("XY", 2) == 2);
        REQUIRE(file.close().is_success());
    }
    CHECK(get() == "01XY456789abc");
}

TEST_CASE("file: missing files and directories are reported, not invented")
{
    Scratch temp;
    AFPFile file(temp.session);
    CHECK(file.open(scratch + "/nope.txt", AFPOpenMode::Read).is_error());
    CHECK(file.error() == -ENOENT);

    // Refused by the bridge before anything reaches the server.
    CHECK(file.open("no-leading-slash.txt", AFPOpenMode::Read).is_error());
    CHECK(file.error() == -EINVAL);
    CHECK(file.open("/" + std::string(900, 'a'), AFPOpenMode::Read).is_error());
    CHECK(file.error() == -ENAMETOOLONG);

    AFPDirEntry entry;
    CHECK(afp_path_stat(temp.session, scratch + "/nope.txt", entry) == -ENOENT);

    std::vector<AFPDirEntry> entries;
    CHECK(afp_path_list(temp.session, scratch + "/nowhere", entries) == -ENOENT);
}

TEST_CASE("file: nothing is created, removed or renamed under a missing directory")
{
    Scratch temp;
    const std::string gone = scratch + "/nowhere";
    AFPFile file(temp.session);
    CHECK(file.open(gone + "/new.txt", AFPOpenMode::Write).is_error());
    CHECK(file.error() == -ENOENT);
    CHECK(afp_path_mkdir(temp.session, gone + "/sub") == -ENOENT);
    CHECK(afp_path_rmdir(temp.session, gone + "/sub") == -ENOENT);
    CHECK(afp_path_remove(temp.session, gone + "/new.txt") == -ENOENT);
    CHECK(afp_path_rename(temp.session, gone + "/a.txt", gone + "/b.txt") == -ENOENT);

    std::vector<AFPDirEntry> entries;
    REQUIRE(afp_path_list(temp.session, scratch, entries) == 0);
    CHECK(entries.empty());
}

TEST_CASE("directory: a listing gives names back as they were written")
{
    Scratch temp;
    // a-diaeresis: the library sends it decomposed to a UTF-8 volume.
    const std::string name = "\xc3\xa4.txt";
    {
        AFPFile file(temp.session);
        REQUIRE(file.open(scratch + "/" + name, AFPOpenMode::Write).is_success());
    }
    std::vector<AFPDirEntry> entries;
    REQUIRE(afp_path_list(temp.session, scratch, entries) == 0);
    REQUIRE(entries.size() == 1);
    CHECK(entries[0].name == name);

    AFPDirEntry entry;
    CHECK(afp_path_stat(temp.session, scratch + "/" + entries[0].name, entry) == 0);
}

TEST_CASE("directory: list, rename, remove, mkdir and rmdir")
{
    Scratch temp;
    {
        AFPFile file(temp.session);
        REQUIRE(file.open(scratch + "/one.txt", AFPOpenMode::Write).is_success());
        REQUIRE(file.write("1", 1) == 1);
    }

    std::vector<AFPDirEntry> entries;
    REQUIRE(afp_path_list(temp.session, scratch, entries) == 0);
    REQUIRE(entries.size() == 1);
    CHECK(entries[0].name == "one.txt");
    CHECK(entries[0].size == 1);
    CHECK_FALSE(entries[0].is_dir);

    CHECK(afp_path_list(temp.session, scratch + "/one.txt", entries) == -ENOTDIR);

    CHECK(afp_path_rename(temp.session, scratch + "/one.txt", scratch + "/two.txt") == 0);
    REQUIRE(afp_path_list(temp.session, scratch, entries) == 0);
    REQUIRE(entries.size() == 1);
    CHECK(entries[0].name == "two.txt");

    CHECK(afp_path_mkdir(temp.session, scratch) == -EEXIST);
    CHECK(afp_path_rmdir(temp.session, scratch) == -ENOTEMPTY);
    CHECK(afp_path_remove(temp.session, scratch + "/two.txt") == 0);
    CHECK(afp_path_remove(temp.session, scratch + "/two.txt") == -ENOENT);

    AFPDirEntry entry;
    REQUIRE(afp_path_stat(temp.session, scratch, entry) == 0);
    CHECK(entry.is_dir);
    CHECK(entry.size == 0);

    // The volume root, which every listing starts from.
    REQUIRE(afp_path_stat(temp.session, "/", entry) == 0);
    CHECK(entry.is_dir);
    REQUIRE(afp_path_list(temp.session, "/", entries) == 0);
    const std::string name = scratch.substr(1);
    CHECK(std::any_of(entries.begin(), entries.end(), [&name](const AFPDirEntry &found) {
        return found.is_dir && found.name == name;
    }));
}

#ifndef _WIN32
TEST_CASE("a port nothing listens on is reported as a refused connection")
{
    int sock = socket(AF_INET, SOCK_STREAM, 0);
    REQUIRE(sock >= 0);
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    REQUIRE(bind(sock, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) == 0);
    socklen_t len = sizeof(addr);
    REQUIRE(getsockname(sock, reinterpret_cast<sockaddr *>(&addr), &len) == 0);
    close(sock);

    AFPSession session(client);
    CHECK(session.open("127.0.0.1", ntohs(addr.sin_port), user, password, volume).is_error());
    CHECK(session.error() == -ECONNREFUSED);
}
#endif
