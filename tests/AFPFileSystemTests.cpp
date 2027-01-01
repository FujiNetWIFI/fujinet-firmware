#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include "AFPFakeBridge.h"

#include "fnFileAFP.h"
#include "fnFsAFP.h"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

namespace
{
const char *mount_url = "afp://user:pw@host/Alpha";

// A session on volume Alpha of a freshly reset fake, to seed it and look inside.
struct Mounted
{
    AFPClient client; // first, as it has to outlive the session
    std::shared_ptr<AFPSession> session = std::make_shared<AFPSession>(client);

    Mounted()
    {
        fake.reset();
        REQUIRE(session->open("host", 0, "user", "pw", "Alpha").is_success());
    }

    void add_file(const std::string &path, const std::string &data)
    {
        AFPFile file(*session);
        REQUIRE(file.open(path, AFPOpenMode::Write).is_success());
        REQUIRE(file.write(data.data(), data.size()) == static_cast<int>(data.size()));
        REQUIRE(file.close().is_success());
    }

    bool has(const std::string &path)
    {
        AFPDirEntry entry;
        return afp_path_stat(*session, path, entry) == 0;
    }
};

std::string read_rest(FileHandler &file)
{
    std::string out;
    char buf[7];
    size_t count;
    while ((count = file.read(buf, 1, sizeof(buf))) > 0)
        out.append(buf, count);
    return out;
}

std::vector<std::string> names_of(FileSystemAFP &files)
{
    std::vector<std::string> names;
    for (fsdir_entry *entry = files.dir_read(); entry != nullptr; entry = files.dir_read())
        names.push_back(entry->filename);
    return names;
}

bool has(const std::vector<std::string> &names, const std::string &name)
{
    return std::count(names.begin(), names.end(), name) == 1;
}
} // namespace

// utils.cpp refers to the speech synthesiser, which is not linked here.
int sam(int, char **) { return 0; }

TEST_CASE("handler: w creates, r reads back, and counts are in items")
{
    Mounted mount;
    {
        FileHandlerAFP file(mount.session);
        REQUIRE(file.open("/a.txt", "w").is_success());
        CHECK(file.write("abcdefgh", 3, 2) == 2); // six bytes
        CHECK(file.tell() == 6);
        CHECK(file.close(false) == 0);
    }

    FileHandlerAFP file(mount.session);
    REQUIRE(file.open("/a.txt", "r").is_success());
    char buf[16] = {0};
    CHECK(file.read(buf, 4, 2) == 1); // six bytes hold one whole item of four
    CHECK(std::string(buf, 6) == "abcdef");
    CHECK(file.read(buf, 4, 2) == 0);
    CHECK(file.close(false) == 0);
}

TEST_CASE("handler: a read is finished even when the server answers in pieces")
{
    Mounted mount;
    mount.add_file("/s.txt", "0123456789");
    fake.max_read = 3;
    FileHandlerAFP file(mount.session);
    REQUIRE(file.open("/s.txt", "r").is_success());
    char buf[16] = {0};
    CHECK(file.read(buf, 1, 10) == 10);
    CHECK(std::string(buf, 10) == "0123456789");
    file.close(false);
}

TEST_CASE("handler: r on a missing file fails; r+ needs the file too")
{
    Mounted mount;
    FileHandlerAFP file(mount.session);
    CHECK(file.open("/nope.txt", "r").is_error());
    CHECK(file.open("/nope.txt", "r+").is_error());
    CHECK(file.open("/nope.txt", "rb+").is_error());
    CHECK_FALSE(mount.has("/nope.txt"));
}

TEST_CASE("handler: r+ reads and writes in place")
{
    Mounted mount;
    mount.add_file("/disk.img", "0123456789");
    FileHandlerAFP file(mount.session);
    REQUIRE(file.open("/disk.img", "rb+").is_success());
    CHECK(file.seek(4, SEEK_SET) == 0);
    CHECK(file.write("XY", 1, 2) == 2);
    CHECK(file.seek(0, SEEK_SET) == 0);
    CHECK(read_rest(file) == "0123XY6789");
    file.close(false);
}

TEST_CASE("handler: w+ truncates and can be read; a+ keeps and appends")
{
    Mounted mount;
    mount.add_file("/log.txt", "old contents");
    {
        FileHandlerAFP file(mount.session);
        REQUIRE(file.open("/log.txt", "w+").is_success());
        CHECK(file.write("new", 1, 3) == 3);
        CHECK(file.seek(0, SEEK_SET) == 0);
        CHECK(read_rest(file) == "new");
        file.close(false);
    }
    FileHandlerAFP file(mount.session);
    REQUIRE(file.open("/log.txt", "a+").is_success());
    CHECK(file.tell() == 3);
    CHECK(file.write("er", 1, 2) == 2);
    CHECK(file.seek(0, SEEK_SET) == 0);
    CHECK(read_rest(file) == "newer");
    file.close(false);
}

TEST_CASE("handler: seek from the current position and the end, and not before the start")
{
    Mounted mount;
    mount.add_file("/s.txt", "0123456789");
    FileHandlerAFP file(mount.session);
    REQUIRE(file.open("/s.txt", "r").is_success());
    CHECK(file.seek(-3, SEEK_END) == 0);
    CHECK(file.tell() == 7);
    CHECK(file.seek(-2, SEEK_CUR) == 0);
    CHECK(file.tell() == 5);
    CHECK(file.seek(-1, SEEK_SET) == -1);
    CHECK(file.seek(-20, SEEK_CUR) == -1);
    CHECK(file.tell() == 5);
    CHECK(file.seek(0, 99) == -1);
    file.close(false);
}

TEST_CASE("handler: after the session closes, calls fail and nothing crashes")
{
    Mounted mount;
    mount.add_file("/s.txt", "0123456789");
    FileHandlerAFP file(mount.session);
    REQUIRE(file.open("/s.txt", "r+").is_success());
    mount.session->close();

    char buf[4];
    CHECK(file.read(buf, 1, 4) == 0);
    CHECK(file.write("ab", 1, 2) == 0);
    file.close(false);
}

TEST_CASE("handler: a bad mode is refused")
{
    Mounted mount;
    FileHandlerAFP file(mount.session);
    CHECK(file.open("/a.txt", "").is_error());
    CHECK(file.open("/a.txt", "x").is_error());
    CHECK(file.open("/a.txt", nullptr).is_error());
    CHECK_FALSE(mount.has("/a.txt"));
}

TEST_CASE("fs: start needs a volume and a server that lets it in")
{
    fake.reset();
    AFPClient client;
    FileSystemAFP files(client);
    CHECK(files.start(nullptr).is_error());
    CHECK(files.start("").is_error());
    CHECK(files.start("afp://host/").is_error());
    CHECK(files.start("afp://user:pw@host/NoSuchVolume").is_error());
    CHECK_FALSE(files.running());

    fake.login_error = -EACCES;
    CHECK(files.start(mount_url).is_error());
    CHECK_FALSE(files.running());

    // A failed start leaves nothing behind, so the next one can work.
    fake.login_error = 0;
    CHECK(files.start(mount_url).is_success());
    CHECK(files.running());
    CHECK(files.start(mount_url).is_error());
}

TEST_CASE("fs: URL credentials win; the arguments are used when it has none")
{
    fake.reset();
    AFPClient client;
    {
        FileSystemAFP files(client);
        REQUIRE(files.start("afp://alice:secret@host/Alpha", "bob", "other").is_success());
        CHECK(fake.last_user == "alice");
        CHECK(fake.last_password == "secret");
    }
    {
        FileSystemAFP files(client);
        REQUIRE(files.start("afp://host/Alpha", "bob", "other").is_success());
        CHECK(fake.last_user == "bob");
        CHECK(fake.last_password == "other");
    }
    FileSystemAFP files(client);
    REQUIRE(files.start("AFP://host/Alpha").is_success());
    CHECK(fake.last_user == "");
}

TEST_CASE("fs: nothing works before start")
{
    fake.reset();
    AFPClient client;
    FileSystemAFP files(client);
    CHECK_FALSE(files.exists("/a.txt"));
    CHECK_FALSE(files.is_dir("/"));
    CHECK(files.mkdir("/sub").is_error());
    CHECK(files.remove("/a.txt").is_error());
    CHECK(files.dir_open("/", nullptr, 0).is_error());
    CHECK(files.filehandler_open("/a.txt", "w") == nullptr);
}

TEST_CASE("fs: exists, is_dir, mkdir, rmdir, rename and remove")
{
    Mounted mount;
    mount.add_file("/a.txt", "abc");
    FileSystemAFP files(mount.client);
    REQUIRE(files.start(mount_url).is_success());

    CHECK(files.exists("/a.txt"));
    CHECK_FALSE(files.exists("/b.txt"));
    CHECK_FALSE(files.is_dir("/a.txt"));
    CHECK(files.is_dir("/"));

    CHECK(files.mkdir("/sub").is_success());
    CHECK(files.is_dir("/sub"));
    CHECK(files.dir_exists("/sub/"));
    CHECK(files.mkdir("/sub").is_error());

    CHECK(files.rename("/a.txt", "/sub/b.txt").is_success());
    CHECK(files.exists("/sub/b.txt"));
    CHECK(files.rmdir("/sub").is_error()); // not empty

    // remove() takes files and directories alike, as the other file systems do.
    CHECK(files.remove("/sub/b.txt").is_success());
    CHECK(files.remove("/sub").is_success());
    CHECK_FALSE(files.exists("/sub"));
    CHECK(files.remove("/sub").is_error());
    CHECK(files.remove(nullptr).is_error());

    CHECK(files.mkdir("/again").is_success());
    CHECK(files.rmdir("/again").is_success());
    CHECK_FALSE(mount.has("/again"));
}

TEST_CASE("fs: a listing skips dot files, filters, and is reused for the same directory")
{
    Mounted mount;
    mount.add_file("/b.atr", "22");
    mount.add_file("/a.atr", "1");
    mount.add_file("/c.txt", "333");
    mount.add_file("/.hidden", "x");
    REQUIRE(afp_path_mkdir(*mount.session, "/games") == 0);
    FileSystemAFP files(mount.client);
    REQUIRE(files.start(mount_url).is_success());

    REQUIRE(files.dir_open("/", "*.atr", 0).is_success());
    std::vector<std::string> names = names_of(files);
    CHECK(has(names, "a.atr"));
    CHECK(has(names, "b.atr"));
    CHECK_FALSE(has(names, "c.txt"));
    CHECK_FALSE(has(names, ".hidden"));
    files.dir_close();

    const int lists = fake.lists;
    REQUIRE(files.dir_open("/", nullptr, 0).is_success());
    CHECK(fake.lists == lists); // from the cache
    names = names_of(files);
    CHECK(has(names, "c.txt"));
    CHECK_FALSE(has(names, ".hidden"));

    REQUIRE(files.dir_open("/games", nullptr, 0).is_success());
    CHECK(fake.lists == lists + 1);
    CHECK(files.dir_read() == nullptr);

    CHECK(files.dir_open("/nowhere", nullptr, 0).is_error());
    CHECK(files.dir_open("/c.txt", nullptr, 0).is_error());
}

TEST_CASE("fs: a change to the volume is seen by the next listing")
{
    Mounted mount;
    mount.add_file("/a.atr", "1");
    FileSystemAFP files(mount.client);
    REQUIRE(files.start(mount_url).is_success());
    REQUIRE(files.dir_open("/", nullptr, 0).is_success());
    CHECK(has(names_of(files), "a.atr"));

    REQUIRE(files.rename("/a.atr", "/b.atr").is_success());
    REQUIRE(files.dir_open("/", nullptr, 0).is_success());
    std::vector<std::string> names = names_of(files);
    CHECK(has(names, "b.atr"));
    CHECK_FALSE(has(names, "a.atr"));

    FileHandler *file = files.filehandler_open("/new.atr", "w");
    REQUIRE(file != nullptr);
    CHECK(file->close() == 0);
    REQUIRE(files.dir_open("/", nullptr, 0).is_success());
    CHECK(has(names_of(files), "new.atr"));

    REQUIRE(files.remove("/new.atr").is_success());
    REQUIRE(files.dir_open("/", nullptr, 0).is_success());
    CHECK_FALSE(has(names_of(files), "new.atr"));
}

TEST_CASE("fs: entries carry size and kind; seek and tell walk the listing")
{
    Mounted mount;
    mount.add_file("/one.bin", "12345");
    REQUIRE(afp_path_mkdir(*mount.session, "/two") == 0);
    FileSystemAFP files(mount.client);
    REQUIRE(files.start(mount_url).is_success());
    REQUIRE(files.dir_open("/", nullptr, 0).is_success());

    uint16_t start = files.dir_tell();
    // dir_read() reuses one entry, so copy each before reading the next.
    fsdir_entry *entry = files.dir_read();
    REQUIRE(entry != nullptr);
    fsdir_entry first = *entry;
    entry = files.dir_read();
    REQUIRE(entry != nullptr);
    fsdir_entry second = *entry;
    std::string first_name = first.filename;
    const fsdir_entry &file = first.isDir ? second : first;
    const fsdir_entry &dir = first.isDir ? first : second;
    CHECK(std::string(file.filename) == "one.bin");
    CHECK(file.size == 5);
    CHECK_FALSE(file.isDir);
    CHECK(std::string(dir.filename) == "two");
    CHECK(dir.isDir);

    CHECK(files.dir_seek(start).is_success());
    fsdir_entry *again = files.dir_read();
    REQUIRE(again != nullptr);
    CHECK(std::string(again->filename) == first_name);
}

TEST_CASE("fs: a mount below the volume root keeps every path below it")
{
    Mounted mount;
    REQUIRE(afp_path_mkdir(*mount.session, "/disks") == 0);
    mount.add_file("/disks/a.atr", "A");
    mount.add_file("/top.txt", "T");
    FileSystemAFP files(mount.client);
    REQUIRE(files.start("afp://user:pw@host/Alpha/disks/").is_success());

    CHECK(files.exists("/a.atr"));
    CHECK(files.exists("a.atr"));
    CHECK_FALSE(files.exists("/top.txt"));
    CHECK(files.is_dir("/"));
    CHECK(files.rename("/a.atr", "/b.atr").is_success());
    CHECK(mount.has("/disks/b.atr"));

    REQUIRE(files.dir_open("/", nullptr, 0).is_success());
    std::vector<std::string> names = names_of(files);
    CHECK(names == std::vector<std::string>{"b.atr"});

    FileHandler *file = files.filehandler_open("/b.atr", "r");
    REQUIRE(file != nullptr);
    char byte = 0;
    CHECK(file->read(&byte, 1, 1) == 1);
    CHECK(byte == 'A');
    CHECK(file->close() == 0);

    CHECK(files.mkdir("/sub").is_success());
    CHECK(mount.has("/disks/sub"));
    CHECK(files.remove("/sub").is_success());
    CHECK(files.remove("/b.atr").is_success());
    CHECK_FALSE(mount.has("/disks/b.atr"));
    CHECK(mount.has("/top.txt"));
}

TEST_CASE("fs: opening a file that is not there gives no handler")
{
    fake.reset();
    AFPClient client;
    FileSystemAFP files(client);
    REQUIRE(files.start(mount_url).is_success());
    CHECK(files.filehandler_open("/a.txt", "r") == nullptr);
    CHECK(files.filehandler_open(nullptr, "r") == nullptr);
    CHECK(files.file_open("/a.txt", "r") == nullptr);

    FileHandler *file = files.filehandler_open("/a.txt", "w");
    REQUIRE(file != nullptr);
    CHECK(file->write("hi", 1, 2) == 2);
    CHECK(file->close() == 0);
    CHECK(files.exists("/a.txt"));

    file = files.filehandler_open("/a.txt", "r");
    REQUIRE(file != nullptr);
    CHECK(FileSystem::filesize(file) == 2);
    CHECK(file->close() == 0);
}

TEST_CASE("fs: a file left open when its mount goes away still works and closes")
{
    Mounted mount;
    mount.add_file("/disk.atr", "0123456789");
    mount.session->close();

    auto files = std::make_unique<FileSystemAFP>(mount.client);
    REQUIRE(files->start(mount_url).is_success());
    FileHandler *file = files->filehandler_open("/disk.atr", "rb+");
    REQUIRE(file != nullptr);

    // fujiHost deletes the file system when a slot is renamed or mounted again,
    // while a disk image on it may still be open.
    files.reset();

    char buf[4] = {0};
    CHECK(file->read(buf, 1, 4) == 4);
    CHECK(std::string(buf, 4) == "0123");
    const int closes = fake.closes;
    const int logouts = fake.logouts;
    CHECK(file->close() == 0);
    CHECK(fake.closes == closes + 1);
    CHECK(fake.logouts == logouts + 1); // the last holder let the login go
}

TEST_CASE("fs: it no longer runs once the server is lost, so a mount starts a new one")
{
    Mounted mount;
    mount.add_file("/disk.atr", "0123456789");
    FileSystemAFP files(mount.client);
    REQUIRE(files.start(mount_url).is_success());
    REQUIRE(files.running());

    fake.gone(mount.session->volume());
    CHECK_FALSE(files.running());
    CHECK_FALSE(files.exists("/disk.atr"));
    CHECK(files.filehandler_open("/disk.atr", "r") == nullptr);

    FileSystemAFP again(mount.client);
    CHECK(again.start(mount_url).is_success());
    CHECK(again.exists("/disk.atr"));
}
