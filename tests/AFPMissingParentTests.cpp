#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <atomic>
#include <cerrno>
#include <cstdint>

#include "AFPTestServer.h"

extern "C" {
#include "afp_protocol.h"

int helper_mount(int port);
void helper_unmount(void);
int helper_creat(const char *path);
int helper_unlink(const char *path);
int helper_mkdir(const char *path);
int helper_rmdir(const char *path);
int helper_rename(const char *from, const char *dest);
int helper_utime(const char *path);
int helper_chmod(const char *path);
int helper_chown(const char *path);
int helper_read_link(const char *path);
int helper_make_link(const char *target, const char *path);
int helper_truncate(const char *path);
}

static std::atomic<int> requests{0};
static std::atomic<bool> parent_is_a_file{false};

// The parameters of a file, of which only its node ID was asked for.
struct FileParms
{
    u16be_t file_bitmap;
    u16be_t folder_bitmap;
    uint8_t is_folder;
    uint8_t pad;
    u32be_t node_id;
} __attribute__((packed));

// Answers a lookup with "not found" or with a file, and all else with "not found".
static DSIReply answer_request(const DSIRequest &request)
{
    requests++;
    if (!parent_is_a_file || request.body.at(0) != afpGetFileDirParms)
        return {kFPObjectNotFound, {}};
    FileParms parms = {};
    parms.file_bitmap = kFPNodeIDBit;
    parms.node_id = 99;
    return {kFPNoErr, wire_bytes(parms)};
}

// Looking for the parent takes one request. A second one would act on another folder.
template <typename Call> static void refused_after_one_lookup(Call call)
{
    const int before = requests;
    CHECK(call() == -ENOENT);
    CHECK(requests - before == 1);
}

static void try_every_operation()
{
    refused_after_one_lookup([] { return helper_creat("/parent/name"); });
    refused_after_one_lookup([] { return helper_unlink("/parent/name"); });
    refused_after_one_lookup([] { return helper_mkdir("/parent/name"); });
    refused_after_one_lookup([] { return helper_rmdir("/parent/name"); });
    refused_after_one_lookup([] { return helper_utime("/parent/name"); });
    refused_after_one_lookup([] { return helper_chmod("/parent/name"); });
    refused_after_one_lookup([] { return helper_chown("/parent/name"); });
    refused_after_one_lookup([] { return helper_read_link("/parent/name"); });
    refused_after_one_lookup([] { return helper_make_link("/target", "/parent/name"); });
    refused_after_one_lookup([] { return helper_truncate("/parent/.AppleDouble/name"); });
    refused_after_one_lookup([] { return helper_rename("/parent/name", "/other"); });
    refused_after_one_lookup([] { return helper_rename("/other", "/parent/name"); });
}

TEST_CASE("an operation below a missing parent is refused")
{
    AFPTestServer server(answer_request);
    REQUIRE(helper_mount(server.port()) == 0);
    try_every_operation();
    parent_is_a_file = true;
    try_every_operation();
    helper_unmount();
}
