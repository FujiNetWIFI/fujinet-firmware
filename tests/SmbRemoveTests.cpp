#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <cerrno>
#include <map>
#include <string>

#include "SMB.h"
#include "fnFsSMB.h"
#include "samlib.h"
#include "fnTcpClient.h"

// TCP.cpp is linked only because Protocol.cpp casts to it; its harness wants this.
FakePeer fake_peer;

// utils.cpp's speech helper is never called here; the stub keeps SAM out of the link.
int sam(int argc, char **argv) { return 0; }

// The folders on the server, and how many files each holds
static std::map<std::string, int> folders;

// These replace all of libsmb2's sync.c that the SMB code calls, so none of the
// real ones are linked.
extern "C"
{
int smb2_connect_share(struct smb2_context *, const char *, const char *, const char *) { return 0; }
int smb2_disconnect_share(struct smb2_context *) { return 0; }

int smb2_stat(struct smb2_context *, const char *path, struct smb2_stat_64 *st)
{
    if (folders.count(path) == 0)
        return -ENOENT;
    *st = {};
    st->smb2_type = SMB2_TYPE_DIRECTORY;
    return 0;
}

// As Samba: success for a folder that is not empty, which stays
int smb2_rmdir(struct smb2_context *, const char *path)
{
    auto folder = folders.find(path);
    if (folder == folders.end())
        return -ENOENT;
    if (folder->second == 0)
        folders.erase(folder);
    return 0;
}

// Not used by these tests
int smb2_unlink(struct smb2_context *, const char *) { return -ENOSYS; }
int smb2_mkdir(struct smb2_context *, const char *) { return -ENOSYS; }
int smb2_rename(struct smb2_context *, const char *, const char *) { return -ENOSYS; }
struct smb2dir *smb2_opendir(struct smb2_context *, const char *) { return nullptr; }
struct smb2fh *smb2_open(struct smb2_context *, const char *, int) { return nullptr; }
int smb2_close(struct smb2_context *, struct smb2fh *) { return -ENOSYS; }
int smb2_fsync(struct smb2_context *, struct smb2fh *) { return -ENOSYS; }
int smb2_read(struct smb2_context *, struct smb2fh *, uint8_t *, uint32_t) { return -ENOSYS; }
int smb2_write(struct smb2_context *, struct smb2fh *, const uint8_t *, uint32_t) { return -ENOSYS; }
int smb2_pread(struct smb2_context *, struct smb2fh *, uint8_t *, uint32_t, uint64_t) { return -ENOSYS; }
int smb2_pwrite(struct smb2_context *, struct smb2fh *, const uint8_t *, uint32_t, uint64_t) { return -ENOSYS; }
}

TEST_CASE("N: rmdir only succeeds when the folder is gone")
{
    folders = {{"empty", 0}, {"full", 2}};
    std::string rx, tx, sp;
    NetworkProtocolSMB smb(&rx, &tx, &sp);

    PeoplesUrlParser empty("smb://server/share/empty");
    CHECK(smb.rmdir(&empty) == FUJI_ERROR::NONE);
    CHECK(folders.count("empty") == 0);

    PeoplesUrlParser full("smb://server/share/full");
    CHECK(smb.rmdir(&full) != FUJI_ERROR::NONE);
    CHECK(smb.error == NDEV_STATUS::GENERAL);

    PeoplesUrlParser missing("smb://server/share/missing");
    CHECK(smb.rmdir(&missing) != FUJI_ERROR::NONE);
    CHECK(smb.error == NDEV_STATUS::FILE_NOT_FOUND);
}

TEST_CASE("FileSystemSMB::remove() only succeeds when the folder is gone")
{
    folders = {{"empty", 0}, {"full", 2}};
    FileSystemSMB fs;
    REQUIRE(fs.start("smb://server/share").is_success());

    CHECK(fs.remove("empty").is_success());
    CHECK(folders.count("empty") == 0);
    CHECK(fs.remove("full").is_error());
    CHECK(fs.remove("missing").is_error());
}
