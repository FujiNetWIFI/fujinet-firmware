#define DOCTEST_CONFIG_IMPLEMENT
#include <doctest/doctest.h>

#include "AFPNetworkUnit.h"

#include <cstdio>
#include <cstdlib>
#include <unistd.h>

// The N: device's AFP scheme over the real library, against the server in the
// AFP_TEST_* variables that AFPSessionLiveTests.cpp describes.  All of it stays
// in one folder of the volume, which each case makes and removes.
static std::string env(const char *name)
{
    const char *value = std::getenv(name);
    return value != nullptr ? value : "";
}

static const std::string host = env("AFP_TEST_HOST");
static const std::string user = env("AFP_TEST_USER");
static const std::string password = env("AFP_TEST_PASSWORD");
static const std::string volume = env("AFP_TEST_VOLUME");
static const std::string server = "AFP://" + host;
static const std::string scratch =
    "fujinet-afp-n-" + std::to_string(static_cast<long>(getpid()));

static AFPClient &the_client()
{
    static AFPClient client; // the library starts once in a program
    return client;
}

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

namespace
{
struct Folder
{
    AFPNetworkUnit unit{the_client(), user, password};
    const std::string address = server + "/" + volume + "/" + scratch;

    Folder() { REQUIRE(unit.protocol.mkdir(unit.parse(address)) == FUJI_ERROR::NONE); }

    ~Folder()
    {
        AFPSession session(the_client());
        std::vector<AFPDirEntry> entries;
        session.open(host, 0, user, password, volume);
        afp_path_list(session, "/" + scratch, entries);
        for (const AFPDirEntry &entry : entries)
            afp_path_remove(session, "/" + scratch + "/" + entry.name);
        CHECK(afp_path_rmdir(session, "/" + scratch) == 0);
    }

    void put(const std::string &name, const std::string &data)
    {
        REQUIRE(unit.open(address + "/" + name, ACCESS_MODE::WRITE) == FUJI_ERROR::NONE);
        CHECK(unit.write(data) == FUJI_ERROR::NONE);
        CHECK(unit.protocol.close() == FUJI_ERROR::NONE);
    }
};

bool has_line(const std::string &listing, const std::string &line)
{
    return listing.find("\n" + line + "\n") != std::string::npos;
}
} // namespace

TEST_CASE("the server lists its volumes, and a volume its folders")
{
    Folder folder;
    CHECK(has_line(folder.unit.list(server + "/"), volume + "/"));
    CHECK(has_line(folder.unit.list(server + "/" + volume + "/"), scratch + "/"));
}

TEST_CASE("write, then read back in pieces that do not divide the size")
{
    std::string data;
    for (int idx = 0; idx < 1000; idx++)
        data += static_cast<char>('A' + idx % 26);

    Folder folder;
    folder.put("data.txt", data);
    REQUIRE(folder.unit.open(folder.address + "/data.txt", ACCESS_MODE::READ) ==
            FUJI_ERROR::NONE);
    CHECK(folder.unit.protocol.available() == 1000);
    CHECK(folder.unit.read_all(256) == data);
    CHECK(folder.unit.protocol.close() == FUJI_ERROR::NONE);
    CHECK(has_line(folder.unit.list(folder.address + "/"), "data.txt"));
}

TEST_CASE("append and update")
{
    Folder folder;
    folder.put("grow.txt", "short");

    REQUIRE(folder.unit.open(folder.address + "/grow.txt", ACCESS_MODE::APPEND) ==
            FUJI_ERROR::NONE);
    CHECK(folder.unit.write("+more") == FUJI_ERROR::NONE);
    folder.unit.protocol.close();

    REQUIRE(folder.unit.open(folder.address + "/grow.txt", ACCESS_MODE::READWRITE) ==
            FUJI_ERROR::NONE);
    CHECK(folder.unit.protocol.seek(2, SEEK_SET) == 2);
    CHECK(folder.unit.write("XY") == FUJI_ERROR::NONE);
    folder.unit.protocol.close();
    CHECK(folder.unit.contents(folder.address + "/grow.txt") == "shXYt+more");
}

TEST_CASE("a '#' in a name is part of the name")
{
    Folder folder;
    folder.put("take#2.txt", "second");
    CHECK(has_line(folder.unit.list(folder.address + "/"), "take#2.txt"));
    CHECK(folder.unit.contents(folder.address + "/take#2.txt") == "second");
}

TEST_CASE("rename and delete")
{
    Folder folder;
    AFPNetworkUnit &unit = folder.unit;
    folder.put("old.txt", "same");

    CHECK(unit.protocol.rename(unit.parse(folder.address + "/old.txt,new.txt")) ==
          FUJI_ERROR::NONE);
    CHECK(unit.contents(folder.address + "/new.txt") == "same");
    CHECK(unit.contents(folder.address + "/old.txt") == "<error>");
    CHECK(unit.protocol.error == NDEV_STATUS::FILE_NOT_FOUND);

    CHECK(unit.protocol.rmdir(unit.parse(folder.address)) != FUJI_ERROR::NONE);
    CHECK(unit.protocol.del(unit.parse(folder.address + "/new.txt")) == FUJI_ERROR::NONE);
    CHECK(unit.list(folder.address + "/") == "\n");
}

TEST_CASE("mkdir makes a folder once")
{
    Folder folder;
    CHECK(folder.unit.protocol.mkdir(folder.unit.parse(folder.address)) != FUJI_ERROR::NONE);
    CHECK(folder.unit.protocol.error == NDEV_STATUS::FILE_EXISTS);
}

TEST_CASE("why an open failed")
{
    AFPNetworkUnit wrong(the_client(), user, password + "-wrong");
    CHECK(wrong.contents(server + "/" + volume + "/file.txt") == "<error>");
    CHECK(wrong.protocol.error == NDEV_STATUS::ACCESS_DENIED);

    AFPNetworkUnit unit(the_client(), user, password);
    CHECK(unit.contents(server + "/no-such-volume/file.txt") == "<error>");
    CHECK(unit.protocol.error == NDEV_STATUS::FILE_NOT_FOUND);

    CHECK(unit.contents("AFP://no-such-host.invalid/" + volume + "/file.txt") == "<error>");
    CHECK(unit.protocol.error == NDEV_STATUS::NETWORK_UNREACHABLE);
}
