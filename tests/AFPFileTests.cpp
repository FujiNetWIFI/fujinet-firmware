#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include "AFPClient.h"
#include "AFPFakeBridge.h"
#include "AFPFile.h"
#include "AFPSession.h"

#include <cerrno>
#include <string>
#include <vector>

// A session on volume Alpha of a freshly reset fake.
struct Mounted
{
    AFPClient client;
    AFPSession session{client};
    Mounted()
    {
        fake.reset();
        REQUIRE(session.open("server", 0, "alice", "secret", "Alpha").is_success());
    }
};

static std::string read_whole(AFPSession &session, const std::string &path)
{
    AFPFile file(session);
    REQUIRE(file.open(path, AFPOpenMode::Read).is_success());
    std::string out;
    char buf[7];
    int count;
    while ((count = file.read(buf, sizeof(buf))) > 0)
        out.append(buf, static_cast<size_t>(count));
    REQUIRE(count == 0);
    return out;
}

static void write_whole(AFPSession &session, const std::string &path, const std::string &data,
                        AFPOpenMode mode = AFPOpenMode::Write)
{
    AFPFile file(session);
    REQUIRE(file.open(path, mode).is_success());
    REQUIRE(file.write(data.data(), data.size()) == static_cast<int>(data.size()));
    REQUIRE(file.close().is_success());
}

TEST_CASE("what is written can be read back")
{
    Mounted mounted;
    write_whole(mounted.session, "/note.txt", "hello, afp");
    CHECK(read_whole(mounted.session, "/note.txt") == "hello, afp");
}

TEST_CASE("opening for read reports the size and starts at the beginning")
{
    Mounted mounted;
    write_whole(mounted.session, "/note.txt", "0123456789");
    AFPFile file(mounted.session);
    REQUIRE(file.open("/note.txt", AFPOpenMode::Read).is_success());
    CHECK(file.is_open());
    CHECK(file.size() == 10);
    CHECK(file.tell() == 0);
}

TEST_CASE("a read that crosses the end returns what is there, then nothing")
{
    Mounted mounted;
    write_whole(mounted.session, "/note.txt", "abcde");
    AFPFile file(mounted.session);
    REQUIRE(file.open("/note.txt", AFPOpenMode::Read).is_success());
    char buf[16];
    CHECK(file.read(buf, sizeof(buf)) == 5);
    CHECK(file.tell() == 5);
    CHECK(file.read(buf, sizeof(buf)) == 0);
    CHECK(file.read(buf, sizeof(buf)) == 0);
}

TEST_CASE("seek moves the next read")
{
    Mounted mounted;
    write_whole(mounted.session, "/note.txt", "0123456789");
    AFPFile file(mounted.session);
    REQUIRE(file.open("/note.txt", AFPOpenMode::Read).is_success());
    file.seek(7);
    char buf[4] = {0};
    CHECK(file.read(buf, 3) == 3);
    CHECK(std::string(buf, 3) == "789");
}

TEST_CASE("opening for write truncates what was there")
{
    Mounted mounted;
    write_whole(mounted.session, "/note.txt", "a long first version");
    write_whole(mounted.session, "/note.txt", "short");
    CHECK(read_whole(mounted.session, "/note.txt") == "short");
}

TEST_CASE("opening for append continues at the end, and creates a missing file")
{
    Mounted mounted;
    write_whole(mounted.session, "/log.txt", "one,", AFPOpenMode::Append);
    write_whole(mounted.session, "/log.txt", "two", AFPOpenMode::Append);
    CHECK(read_whole(mounted.session, "/log.txt") == "one,two");
}

TEST_CASE("update reads and writes in place without truncating")
{
    Mounted mounted;
    write_whole(mounted.session, "/note.txt", "0123456789");
    AFPFile file(mounted.session);
    REQUIRE(file.open("/note.txt", AFPOpenMode::Update).is_success());
    file.seek(2);
    CHECK(file.write("XY", 2) == 2);
    CHECK(file.size() == 10);
    REQUIRE(file.close().is_success());
    CHECK(read_whole(mounted.session, "/note.txt") == "01XY456789");
}

TEST_CASE("a write past the end grows the file")
{
    Mounted mounted;
    AFPFile file(mounted.session);
    REQUIRE(file.open("/note.txt", AFPOpenMode::Write).is_success());
    CHECK(file.write("abc", 3) == 3);
    CHECK(file.write("def", 3) == 3);
    CHECK(file.size() == 6);
    CHECK(file.tell() == 6);
}

TEST_CASE("a missing file cannot be read or updated")
{
    Mounted mounted;
    AFPFile file(mounted.session);
    CHECK(file.open("/nope.txt", AFPOpenMode::Read).is_error());
    CHECK(file.error() == -ENOENT);
    CHECK_FALSE(file.is_open());
    CHECK(file.open("/nope.txt", AFPOpenMode::Update).is_error());
    CHECK(file.error() == -ENOENT);
}

TEST_CASE("a directory cannot be opened as a file")
{
    Mounted mounted;
    REQUIRE(afp_path_mkdir(mounted.session, "/docs") == 0);
    AFPFile file(mounted.session);
    CHECK(file.open("/docs", AFPOpenMode::Read).is_error());
    CHECK(file.error() == -EISDIR);
}

TEST_CASE("a directory is refused in every mode, even by a server that would open it")
{
    Mounted mounted;
    REQUIRE(afp_path_mkdir(mounted.session, "/docs") == 0);
    fake.dirs_open_as_files = true;
    for (AFPOpenMode mode :
         {AFPOpenMode::Read, AFPOpenMode::Write, AFPOpenMode::Append, AFPOpenMode::Update})
    {
        CAPTURE(static_cast<int>(mode));
        AFPFile file(mounted.session);
        CHECK(file.open("/docs", mode).is_error());
        CHECK(file.error() == -EISDIR);
        CHECK_FALSE(file.is_open());
        CHECK(fake.closes == fake.opens);
    }
}

TEST_CASE("an append whose size cannot be read fails instead of starting at the beginning")
{
    Mounted mounted;
    write_whole(mounted.session, "/log.txt", "keep this");
    fake.stat_error = -EIO;
    AFPFile file(mounted.session);
    CHECK(file.open("/log.txt", AFPOpenMode::Append).is_error());
    CHECK(file.error() == -EIO);
    CHECK_FALSE(file.is_open());
    CHECK(fake.closes == fake.opens);
    fake.stat_error = 0;
    CHECK(read_whole(mounted.session, "/log.txt") == "keep this");
}

TEST_CASE("a short read is not the end of the file")
{
    Mounted mounted;
    write_whole(mounted.session, "/note.txt", "0123456789");
    fake.max_read = 3;
    AFPFile file(mounted.session);
    REQUIRE(file.open("/note.txt", AFPOpenMode::Read).is_success());
    char buf[16];
    CHECK(file.read(buf, sizeof(buf)) == 3);
    CHECK(file.tell() == 3);
    CHECK(read_whole(mounted.session, "/note.txt") == "0123456789");
}

TEST_CASE("zero-length reads and writes do nothing")
{
    Mounted mounted;
    AFPFile file(mounted.session);
    REQUIRE(file.open("/note.txt", AFPOpenMode::Write).is_success());
    char byte = 0;
    CHECK(file.write(&byte, 0) == 0);
    CHECK(file.read(&byte, 0) == 0);
    CHECK(file.tell() == 0);
    CHECK(file.size() == 0);
}

TEST_CASE("a file cannot be created in a directory that does not exist")
{
    Mounted mounted;
    AFPFile file(mounted.session);
    CHECK(file.open("/nowhere/note.txt", AFPOpenMode::Write).is_error());
    CHECK(file.error() == -ENOENT);
}

TEST_CASE("reads and writes on a file that is not open are refused")
{
    Mounted mounted;
    AFPFile file(mounted.session);
    char buf[4];
    CHECK(file.read(buf, sizeof(buf)) == -EBADF);
    CHECK(file.write("x", 1) == -EBADF);
    CHECK(file.close().is_success());
}

TEST_CASE("the destructor closes the file")
{
    Mounted mounted;
    {
        AFPFile file(mounted.session);
        REQUIRE(file.open("/note.txt", AFPOpenMode::Write).is_success());
    }
    CHECK(fake.opens == 1);
    CHECK(fake.closes == 1);
}

TEST_CASE("opening again closes what was open")
{
    Mounted mounted;
    AFPFile file(mounted.session);
    REQUIRE(file.open("/a.txt", AFPOpenMode::Write).is_success());
    REQUIRE(file.open("/b.txt", AFPOpenMode::Write).is_success());
    CHECK(fake.closes == 1);
}

TEST_CASE("a session with no volume refuses every operation")
{
    fake.reset();
    AFPClient client;
    AFPSession session(client);
    AFPFile file(session);
    AFPDirEntry entry;
    std::vector<AFPDirEntry> entries;
    CHECK(file.open("/note.txt", AFPOpenMode::Write).is_error());
    CHECK(file.error() == -ENOTCONN);
    CHECK(afp_path_stat(session, "/", entry) == -ENOTCONN);
    CHECK(afp_path_list(session, "/", entries) == -ENOTCONN);
    CHECK(afp_path_remove(session, "/x") == -ENOTCONN);
    CHECK(afp_path_rename(session, "/x", "/y") == -ENOTCONN);
    CHECK(afp_path_mkdir(session, "/x") == -ENOTCONN);
    CHECK(afp_path_rmdir(session, "/x") == -ENOTCONN);
    uint64_t bytes = 0;
    CHECK(afp_volume_free_space(session, bytes) == -ENOTCONN);
}

TEST_CASE(
    "after the server ends the session an open file fails cleanly and is not closed twice")
{
    Mounted mounted;
    AFPFile file(mounted.session);
    REQUIRE(file.open("/note.txt", AFPOpenMode::Write).is_success());

    // What the library does: unmount, which frees every open file handle.
    afp_volume *volume = mounted.session.volume();
    volume->attached = false;
    volume->open_files.clear();
    fake.gone(volume);

    char buf[4];
    CHECK(file.read(buf, sizeof(buf)) == -ENOTCONN);
    CHECK(file.write("x", 1) == -ENOTCONN);
    CHECK(file.close().is_success());
    CHECK_FALSE(file.is_open());
    CHECK(fake.closes == 0);
}

TEST_CASE("a file opened before the session was reopened is not handed back to the library")
{
    Mounted mounted;
    AFPFile file(mounted.session);
    REQUIRE(file.open("/note.txt", AFPOpenMode::Write).is_success());

    // Closing the session unmounts, which frees the handle; reopening
    // attaches the same volume again.
    mounted.session.close();
    REQUIRE(mounted.session.open("server", 0, "alice", "secret", "Alpha").is_success());

    char buf[4];
    CHECK(file.read(buf, sizeof(buf)) == -ENOTCONN);
    CHECK(file.write("x", 1) == -ENOTCONN);
    CHECK(file.close().is_success());
    CHECK(fake.closes == 0);
}

TEST_CASE("stat tells files from directories")
{
    Mounted mounted;
    write_whole(mounted.session, "/note.txt", "12345");
    REQUIRE(afp_path_mkdir(mounted.session, "/docs") == 0);

    AFPDirEntry entry;
    REQUIRE(afp_path_stat(mounted.session, "/note.txt", entry) == 0);
    CHECK(entry.name == "note.txt");
    CHECK_FALSE(entry.is_dir);
    CHECK(entry.size == 5);

    REQUIRE(afp_path_stat(mounted.session, "/docs", entry) == 0);
    CHECK(entry.is_dir);

    REQUIRE(afp_path_stat(mounted.session, "/", entry) == 0);
    CHECK(entry.is_dir);
    CHECK(entry.name.empty());

    CHECK(afp_path_stat(mounted.session, "/nope", entry) == -ENOENT);
}

TEST_CASE("stat and a listing tell when an entry was made and changed")
{
    Mounted mounted;
    write_whole(mounted.session, "/note.txt", "12345");
    FakeNode &node = fake.servers["alice"].volumes[0].nodes["/note.txt"];
    node.created = 1000;
    node.modified = 2000;

    AFPDirEntry entry;
    REQUIRE(afp_path_stat(mounted.session, "/note.txt", entry) == 0);
    CHECK(entry.created == 1000);
    CHECK(entry.modified == 2000);

    std::vector<AFPDirEntry> root;
    REQUIRE(afp_path_list(mounted.session, "/", root) == 0);
    REQUIRE(root.size() == 1);
    CHECK(root[0].created == 1000);
    CHECK(root[0].modified == 2000);
}

TEST_CASE("the free space is the server's, or its error")
{
    Mounted mounted;
    uint64_t bytes = 0;
    fake.free_bytes = 5000000000ULL;
    REQUIRE(afp_volume_free_space(mounted.session, bytes) == 0);
    CHECK(bytes == 5000000000ULL);

    fake.free_error = -EIO;
    CHECK(afp_volume_free_space(mounted.session, bytes) == -EIO);
}

TEST_CASE("a listing has every entry of that directory and no others")
{
    Mounted mounted;
    write_whole(mounted.session, "/a.txt", "1");
    REQUIRE(afp_path_mkdir(mounted.session, "/docs") == 0);
    write_whole(mounted.session, "/docs/inner.txt", "22");

    std::vector<AFPDirEntry> root;
    REQUIRE(afp_path_list(mounted.session, "/", root) == 0);
    REQUIRE(root.size() == 2);
    CHECK(root[0].name == "a.txt");
    CHECK_FALSE(root[0].is_dir);
    CHECK(root[0].size == 1);
    CHECK(root[1].name == "docs");
    CHECK(root[1].is_dir);

    std::vector<AFPDirEntry> docs;
    REQUIRE(afp_path_list(mounted.session, "/docs", docs) == 0);
    REQUIRE(docs.size() == 1);
    CHECK(docs[0].name == "inner.txt");
    CHECK(docs[0].size == 2);
}

TEST_CASE("listing replaces what the vector held")
{
    Mounted mounted;
    std::vector<AFPDirEntry> entries(3);
    REQUIRE(afp_path_list(mounted.session, "/", entries) == 0);
    CHECK(entries.empty());
}

TEST_CASE("listing something that is not a directory is an error, not an empty listing")
{
    Mounted mounted;
    write_whole(mounted.session, "/a.txt", "1");
    std::vector<AFPDirEntry> entries;
    CHECK(afp_path_list(mounted.session, "/nope", entries) == -ENOENT);
    CHECK(afp_path_list(mounted.session, "/a.txt", entries) == -ENOTDIR);
}

TEST_CASE("remove, rename, mkdir and rmdir report what the server says")
{
    Mounted mounted;
    write_whole(mounted.session, "/a.txt", "1");

    CHECK(afp_path_rename(mounted.session, "/a.txt", "/b.txt") == 0);
    CHECK(read_whole(mounted.session, "/b.txt") == "1");
    CHECK(afp_path_rename(mounted.session, "/a.txt", "/c.txt") == -ENOENT);

    CHECK(afp_path_mkdir(mounted.session, "/docs") == 0);
    CHECK(afp_path_mkdir(mounted.session, "/docs") == -EEXIST);
    write_whole(mounted.session, "/docs/inner.txt", "2");
    CHECK(afp_path_rmdir(mounted.session, "/docs") == -ENOTEMPTY);
    CHECK(afp_path_remove(mounted.session, "/docs/inner.txt") == 0);
    CHECK(afp_path_rmdir(mounted.session, "/docs") == 0);

    CHECK(afp_path_remove(mounted.session, "/b.txt") == 0);
    CHECK(afp_path_remove(mounted.session, "/b.txt") == -ENOENT);
}
