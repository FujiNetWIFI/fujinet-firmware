#define DOCTEST_CONFIG_IMPLEMENT
#include <doctest/doctest.h>

#include "fnFsAFP.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include <unistd.h>

#ifdef _WIN32
#include <winsock2.h>
#endif

// The same AFP_TEST_* variables as AFPSessionLiveTests.cpp.  Everything is
// done inside one directory on the volume, /fujinet-afp-fs-<pid>, which is
// removed at the end whatever happened; nothing else is touched.
static std::string env(const char *name)
{
    const char *value = std::getenv(name);
    return value != nullptr ? value : "";
}

static const std::string host = env("AFP_TEST_HOST");
static const std::string user = env("AFP_TEST_USER");
static const std::string password = env("AFP_TEST_PASSWORD");
static const std::string volume = env("AFP_TEST_VOLUME");

static const std::string scratch =
    "fujinet-afp-fs-" + std::to_string(static_cast<long>(getpid()));
static const std::string url = "afp://" + host + "/" + volume;

static AFPClient &the_client()
{
    static AFPClient client; // the library starts once in a program
    return client;
}

// utils.cpp refers to the speech synthesiser, which is not linked here.
int sam(int, char **) { return 0; }

int main(int argc, char **argv)
{
    if (host.empty())
    {
        std::puts("skipped: AFP_TEST_HOST is not set");
        return 77;
    }

#ifdef _WIN32
    WSADATA wsa; // src/main.cpp does this in the real program
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0)
        return 1;
#endif

    doctest::Context context(argc, argv);
    int result = context.run();

    // Whatever a failed or filtered run left behind; nothing if it went well.
    FileSystemAFP files{the_client()};
    if (files.start(url.c_str(), user.c_str(), password.c_str()).is_success())
    {
        const std::string dir = "/" + scratch;
        for (const char *name : {"/disk.bin", "/note.txt", "/renamed.txt"})
            files.remove((dir + name).c_str());
        files.remove(dir.c_str());
    }
    return result;
}

// The volume, mounted the way a host slot would be but with the login passed in.
struct Mount
{
    FileSystemAFP files{the_client()};
    explicit Mount(const std::string &where = url)
    {
        REQUIRE(files.start(where.c_str(), user.c_str(), password.c_str()).is_success());
    }
};

static std::vector<std::string> names_of(FileSystemAFP &files, const std::string &dir,
                                         const char *pattern = nullptr)
{
    std::vector<std::string> names;
    if (files.dir_open(dir.c_str(), pattern, 0).is_error())
        return {"<error>"};
    for (fsdir_entry *entry = files.dir_read(); entry != nullptr; entry = files.dir_read())
        names.push_back(entry->filename);
    files.dir_close();
    return names;
}

static bool has(const std::vector<std::string> &names, const std::string &name)
{
    return std::count(names.begin(), names.end(), name) == 1;
}

static std::string pattern_bytes(size_t count)
{
    std::string data;
    for (size_t index = 0; index < count; index++)
        data += static_cast<char>('a' + index % 26);
    return data;
}

static std::string read_all(FileSystemAFP &files, const std::string &path, size_t chunk)
{
    FileHandler *file = files.filehandler_open(path.c_str(), "r");
    if (file == nullptr)
        return "<error>";
    std::string out, buf(chunk, '\0');
    size_t count;
    while ((count = file->read(&buf[0], 1, chunk)) > 0)
        out.append(buf, 0, count);
    file->close();
    return out;
}

static const std::string dir = "/" + scratch;

TEST_CASE("a wrong password does not mount; the right one does")
{
    FileSystemAFP files{the_client()};
    const std::string wrong = password + "-wrong";
    CHECK(files.start(url.c_str(), user.c_str(), wrong.c_str()).is_error());
    CHECK_FALSE(files.running());
    CHECK(files.start(url.c_str(), user.c_str(), password.c_str()).is_success());
    CHECK(files.running());
}

TEST_CASE("a volume the server does not have does not mount")
{
    FileSystemAFP files{the_client()};
    const std::string nowhere = "afp://" + host + "/no-such-volume-here";
    CHECK(files.start(nowhere.c_str(), user.c_str(), password.c_str()).is_error());
    CHECK_FALSE(files.running());
}

TEST_CASE("mkdir makes the scratch directory")
{
    Mount mount;
    REQUIRE(mount.files.mkdir(dir.c_str()).is_success());
    CHECK(mount.files.is_dir(dir.c_str()));
    CHECK(mount.files.dir_exists((dir + "/").c_str()));
    CHECK(mount.files.exists(dir.c_str()));
    CHECK_FALSE(mount.files.exists((dir + "/nothing.bin").c_str()));
    CHECK(mount.files.mkdir(dir.c_str()).is_error());
    CHECK(has(names_of(mount.files, "/"), scratch));
}

TEST_CASE("a file written through a handler reads back the same")
{
    Mount mount;
    const std::string data = pattern_bytes(3000);
    const std::string path = dir + "/disk.bin";

    FileHandler *file = mount.files.filehandler_open(path.c_str(), "w");
    REQUIRE(file != nullptr);
    CHECK(file->write(data.data(), 1, 2000) == 2000);
    CHECK(file->write(data.data() + 2000, 1, 1000) == 1000);
    CHECK(file->close() == 0);

    CHECK(read_all(mount.files, path, 512) == data);

    file = mount.files.filehandler_open(path.c_str(), "r");
    REQUIRE(file != nullptr);
    CHECK(FileSystem::filesize(file) == 3000);
    CHECK(file->close() == 0);
}

TEST_CASE("a disk image is changed in place through rb+")
{
    Mount mount;
    const std::string path = dir + "/disk.bin";
    std::string expected = pattern_bytes(3000);
    expected.replace(1024, 16, "0123456789ABCDEF");

    FileHandler *file = mount.files.filehandler_open(path.c_str(), "rb+");
    REQUIRE(file != nullptr);
    CHECK(file->seek(1024, SEEK_SET) == 0);
    CHECK(file->write("0123456789ABCDEF", 16, 1) == 1);
    char back[16];
    CHECK(file->seek(-16, SEEK_CUR) == 0);
    CHECK(file->read(back, 1, 16) == 16);
    CHECK(std::string(back, 16) == "0123456789ABCDEF");
    CHECK(file->close() == 0);

    CHECK(read_all(mount.files, path, 700) == expected);
}

TEST_CASE("a listing filters, carries sizes, and follows a rename")
{
    Mount mount;
    FileHandler *file = mount.files.filehandler_open((dir + "/note.txt").c_str(), "w");
    REQUIRE(file != nullptr);
    CHECK(file->write("hello", 1, 5) == 5);
    CHECK(file->close() == 0);

    std::vector<std::string> names = names_of(mount.files, dir, "*.bin");
    CHECK(has(names, "disk.bin"));
    CHECK_FALSE(has(names, "note.txt"));

    REQUIRE(mount.files.dir_open(dir.c_str(), nullptr, 0).is_success());
    bool found = false;
    for (fsdir_entry *entry = mount.files.dir_read(); entry != nullptr;
         entry = mount.files.dir_read())
    {
        if (std::string(entry->filename) != "disk.bin")
            continue;
        found = true;
        CHECK(entry->size == 3000);
        CHECK_FALSE(entry->isDir);
    }
    CHECK(found);

    REQUIRE(mount.files.rename((dir + "/note.txt").c_str(), (dir + "/renamed.txt").c_str())
                .is_success());
    names = names_of(mount.files, dir);
    CHECK(has(names, "renamed.txt"));
    CHECK_FALSE(has(names, "note.txt"));
    CHECK(names_of(mount.files, dir + "/nowhere") == std::vector<std::string>{"<error>"});
}

TEST_CASE("a mount on the scratch directory sees only what is in it")
{
    Mount mount(url + dir);
    CHECK(mount.files.is_dir("/"));
    CHECK(mount.files.exists("/disk.bin"));
    std::vector<std::string> names = names_of(mount.files, "/");
    CHECK(names.size() == 2);
    CHECK(has(names, "disk.bin"));
    CHECK(has(names, "renamed.txt"));
    CHECK(read_all(mount.files, "/renamed.txt", 64) == "hello");
}

TEST_CASE("remove empties the scratch directory and takes it away")
{
    Mount mount;
    CHECK(mount.files.rmdir(dir.c_str()).is_error()); // not empty

    // Present only when an earlier case failed part way.
    mount.files.remove((dir + "/note.txt").c_str());

    CHECK(mount.files.remove((dir + "/disk.bin").c_str()).is_success());
    CHECK(mount.files.remove((dir + "/renamed.txt").c_str()).is_success());
    CHECK(mount.files.remove((dir + "/disk.bin").c_str()).is_error());
    CHECK(names_of(mount.files, dir).empty());

    CHECK(mount.files.remove(dir.c_str()).is_success());
    CHECK_FALSE(mount.files.exists(dir.c_str()));
    CHECK_FALSE(has(names_of(mount.files, "/"), scratch));
}
