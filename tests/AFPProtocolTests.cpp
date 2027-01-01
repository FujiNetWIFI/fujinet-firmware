#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include "AFPFakeBridge.h"
#include "AFPNetworkUnit.h"

namespace
{
const std::string server = "AFP://server";

// A unit of its own client, and a server whose volume Alpha holds two files
// and a folder.
struct Device
{
    AFPClient client;
    AFPNetworkUnit unit{client, "user", "secret"};

    Device()
    {
        fake.reset();
        unit.open(server + "/", ACCESS_MODE::DIRECTORY); // makes the fake's volumes
        unit.protocol.close();
        nodes()["/readme.txt"].data = "hello world";
        nodes()["/A Long File Name.text"].data = "found";
        nodes()["/apps"].dir = true;
    }

    static std::map<std::string, FakeNode> &nodes()
    {
        return fake.servers["user"].volumes[0].nodes;
    }
};
} // namespace

TEST_CASE("with no volume, the volumes are the listing")
{
    Device device;
    for (const char *path : {"/", "/*.*", "/-"})
    {
        CAPTURE(path);
        CHECK(device.unit.list(server + path) == "\nAlpha/\nBeta/\n");
    }
}

TEST_CASE("a folder lists its files and folders")
{
    Device device;
    CHECK(device.unit.list(server + "/Alpha/") ==
          "\nA Long File Name.text\napps/\nreadme.txt\n");
    CHECK(device.unit.list(server + "/Alpha/apps/") == "\n");
    CHECK(device.unit.list(server + "/Alpha/gone/") == "<error>");
    CHECK(device.unit.protocol.error == NDEV_STATUS::FILE_NOT_FOUND);
}

TEST_CASE("a read returns all it was asked for when the server sends less")
{
    Device device;
    fake.max_read = 3;
    REQUIRE(device.unit.open(server + "/Alpha/readme.txt", ACCESS_MODE::READ) ==
            FUJI_ERROR::NONE);
    CHECK(device.unit.protocol.available() == 11);
    CHECK(device.unit.read_all(8) == "hello world");

    NetworkStatus status;
    device.unit.protocol.status(&status);
    CHECK(status.error == NDEV_STATUS::END_OF_FILE);
}

TEST_CASE("write replaces, append continues and update writes in place")
{
    Device device;
    const std::string path = server + "/Alpha/readme.txt";

    REQUIRE(device.unit.open(path, ACCESS_MODE::WRITE) == FUJI_ERROR::NONE);
    CHECK(device.unit.write("short") == FUJI_ERROR::NONE);
    device.unit.protocol.close();
    CHECK(device.nodes()["/readme.txt"].data == "short");

    REQUIRE(device.unit.open(path, ACCESS_MODE::APPEND) == FUJI_ERROR::NONE);
    CHECK(device.unit.write("+more") == FUJI_ERROR::NONE);
    device.unit.protocol.close();
    CHECK(device.nodes()["/readme.txt"].data == "short+more");

    REQUIRE(device.unit.open(path, ACCESS_MODE::READWRITE) == FUJI_ERROR::NONE);
    CHECK(device.unit.protocol.seek(2, SEEK_SET) == 2);
    CHECK(device.unit.write("XY") == FUJI_ERROR::NONE);
    device.unit.protocol.close();
    CHECK(device.nodes()["/readme.txt"].data == "shXYt+more");
}

TEST_CASE("a write goes on when the server takes less, and fails when it takes nothing")
{
    Device device;
    REQUIRE(device.unit.open(server + "/Alpha/readme.txt", ACCESS_MODE::WRITE) ==
            FUJI_ERROR::NONE);
    fake.max_write = 3;
    CHECK(device.unit.write("in three pieces") == FUJI_ERROR::NONE);
    CHECK(device.nodes()["/readme.txt"].data == "in three pieces");

    fake.max_write = 0;
    CHECK(device.unit.write("lost") != FUJI_ERROR::NONE);
    CHECK(device.unit.protocol.error == NDEV_STATUS::GENERAL);
}

TEST_CASE("writing to a file opened for reading is refused")
{
    Device device;
    REQUIRE(device.unit.open(server + "/Alpha/readme.txt", ACCESS_MODE::READ) ==
            FUJI_ERROR::NONE);
    CHECK(device.unit.write("no") != FUJI_ERROR::NONE);
    CHECK(device.unit.protocol.error == NDEV_STATUS::ACCESS_DENIED);
}

TEST_CASE("seek stops at the start and leaves nothing to read past the end")
{
    Device device;
    REQUIRE(device.unit.open(server + "/Alpha/readme.txt", ACCESS_MODE::READ) ==
            FUJI_ERROR::NONE);
    CHECK(device.unit.protocol.seek(5, SEEK_END) == 6);
    CHECK(device.unit.read_all(256) == "world");

    CHECK(device.unit.protocol.seek(-5, SEEK_SET) == 0);
    CHECK(device.unit.protocol.available() == 11);
    CHECK(device.unit.protocol.seek(6, SEEK_SET) == 6);
    CHECK(device.unit.protocol.seek(-2, SEEK_CUR) == 4);
    CHECK(device.unit.read_all(256) == "o world");

    CHECK(device.unit.protocol.seek(100, SEEK_SET) == 100);
    CHECK(device.unit.protocol.available() == 0);
}

TEST_CASE("a seek drops what was read but not collected")
{
    Device device;
    REQUIRE(device.unit.open(server + "/Alpha/readme.txt", ACCESS_MODE::READ) ==
            FUJI_ERROR::NONE);
    REQUIRE(device.unit.protocol.read(4) == FUJI_ERROR::NONE);
    CHECK(device.unit.protocol.seek(0, SEEK_SET) == 0);
    CHECK(device.unit.read_all(256) == "hello world");
}

TEST_CASE("a file is found by its crunched name")
{
    Device device;
    const std::string crunched = util_crunch_platform("A Long File Name.text");
    REQUIRE(crunched != "A Long File Name.text");
    CHECK(device.unit.contents(server + "/Alpha/" + crunched) == "found");
}

TEST_CASE("rename, delete, mkdir and rmdir change the volume and let go of it")
{
    Device device;
    AFPNetworkUnit &unit = device.unit;
    const std::string volume = server + "/Alpha/";

    CHECK(unit.protocol.rename(unit.parse(volume + "readme.txt,new.txt")) == FUJI_ERROR::NONE);
    CHECK(device.nodes().count("/readme.txt") == 0);
    CHECK(device.nodes()["/new.txt"].data == "hello world");

    CHECK(unit.protocol.del(unit.parse(volume + "new.txt")) == FUJI_ERROR::NONE);
    CHECK(device.nodes().count("/new.txt") == 0);
    CHECK(unit.protocol.del(unit.parse(volume + "new.txt")) != FUJI_ERROR::NONE);
    CHECK(unit.protocol.error == NDEV_STATUS::FILE_NOT_FOUND);

    CHECK(unit.protocol.mkdir(unit.parse(volume + "apps/games")) == FUJI_ERROR::NONE);
    CHECK(device.nodes()["/apps/games"].dir);
    CHECK(unit.protocol.mkdir(unit.parse(volume + "apps")) != FUJI_ERROR::NONE);
    CHECK(unit.protocol.error == NDEV_STATUS::FILE_EXISTS);

    CHECK(unit.protocol.rmdir(unit.parse(volume + "apps/games/")) == FUJI_ERROR::NONE);
    CHECK(device.nodes().count("/apps/games") == 0);

    CHECK(fake.attaches == fake.detaches);
}

TEST_CASE("an open that fails lets go of the volume and keeps its error")
{
    Device device;
    CHECK(device.unit.open(server + "/Alpha/gone.txt", ACCESS_MODE::READ) != FUJI_ERROR::NONE);
    CHECK(device.unit.protocol.error == NDEV_STATUS::FILE_NOT_FOUND);
    CHECK(fake.attaches == 1);
    CHECK(fake.detaches == 1);
}

TEST_CASE("a login in the URL is used before the device's own")
{
    Device device;
    device.unit.contents("AFP://other:word@server/Alpha/readme.txt");
    CHECK(fake.last_user == "other");
    CHECK(fake.last_password == "word");

    device.unit.contents(server + "/Alpha/readme.txt");
    CHECK(fake.last_user == "user");
    CHECK(fake.last_password == "secret");
}

TEST_CASE("no login at all is an empty user")
{
    Device device;
    device.unit.protocol.login = nullptr;
    device.unit.protocol.password = nullptr;
    device.unit.contents(server + "/Alpha/readme.txt");
    CHECK(fake.last_user.empty());
    CHECK(fake.last_password.empty());
}

TEST_CASE("two units share one attachment")
{
    Device device;
    AFPNetworkUnit second(device.client, "user", "secret");
    const std::string path = server + "/Alpha/readme.txt";

    REQUIRE(device.unit.open(path, ACCESS_MODE::READ) == FUJI_ERROR::NONE);
    CHECK(second.contents(path) == "hello world");
    CHECK(fake.attaches == 1);
    CHECK(fake.detaches == 0);
    CHECK(device.unit.read_all(256) == "hello world");
    device.unit.protocol.close();
    CHECK(fake.detaches == 1);
}

TEST_CASE("why it failed")
{
    const std::vector<std::pair<int, nDevStatus_t>> causes = {
        {-ENOENT, NDEV_STATUS::FILE_NOT_FOUND},
        {-EEXIST, NDEV_STATUS::FILE_EXISTS},
        {-EACCES, NDEV_STATUS::ACCESS_DENIED},
        {-EPERM, NDEV_STATUS::ACCESS_DENIED},
        {-EROFS, NDEV_STATUS::ACCESS_DENIED},
        {-ENOSPC, NDEV_STATUS::NO_SPACE_ON_DEVICE},
        {-EISDIR, NDEV_STATUS::INVALID_DEVICESPEC},
        {-ENOTDIR, NDEV_STATUS::INVALID_DEVICESPEC},
        {-EINVAL, NDEV_STATUS::INVALID_DEVICESPEC},
        {-ENAMETOOLONG, NDEV_STATUS::INVALID_DEVICESPEC},
        {-EHOSTUNREACH, NDEV_STATUS::NETWORK_UNREACHABLE},
        {-ENETUNREACH, NDEV_STATUS::NETWORK_UNREACHABLE},
        {-ECONNREFUSED, NDEV_STATUS::CONNECTION_REFUSED},
        {-ETIMEDOUT, NDEV_STATUS::SOCKET_TIMEOUT},
        {-ENOTCONN, NDEV_STATUS::NOT_CONNECTED},
        {-EIO, NDEV_STATUS::GENERAL},
    };

    Device device;
    for (const auto &[cause, status] : causes)
    {
        CAPTURE(cause);
        fake.login_error = cause;
        CHECK(device.unit.open(server + "/Alpha/readme.txt", ACCESS_MODE::READ) !=
              FUJI_ERROR::NONE);
        CHECK(device.unit.protocol.error == status);
    }
}
