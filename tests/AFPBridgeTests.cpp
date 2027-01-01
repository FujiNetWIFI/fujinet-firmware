#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <atomic>
#include <cerrno>
#include <climits>
#include <cstdint>
#include <string>

#include "AFPBridge.h"
#include "AFPTestServer.h"

extern "C"
{
#include "afp_protocol.h"

    struct afp_volume *helper_mount(int port);
    void helper_unmount(void);
    struct afp_file_info *helper_file(void);
}

struct OpenVolumeReply
{
    u16be_t bitmap;
    u16be_t attributes;
    u16be_t signature;
} __attribute__((packed));

struct OpenForkReply
{
    u16be_t bitmap;
    u16be_t fork_id;
} __attribute__((packed));

struct VolumeParms
{
    u16be_t bitmap;
    u32be_t free_high;
    u32be_t free_low;
    u32be_t total_high;
    u32be_t total_low;
    u32be_t block_size;
} __attribute__((packed));

struct FileParms
{
    u16be_t file_bitmap;
    u16be_t dir_bitmap;
    uint8_t is_dir;
    uint8_t pad;
    u32be_t created; // Seconds since 2000.
    u32be_t modified;
} __attribute__((packed));

// Answers every read the same way.  Every path on it is an empty file.
class BridgeServer
{
public:
    explicit BridgeServer(int32_t result, const std::string &data = "")
        : _answer{result, ByteBuffer(data.begin(), data.end())},
          _volume(helper_mount(_server.port()))
    {
        REQUIRE(_volume != nullptr);
    }

    ~BridgeServer()
    {
        if (_volume != nullptr)
            helper_unmount();
    }

    afp_volume *volume() const { return _volume; }
    int requests() const { return _requests; }
    int truncations() const { return _truncations; }
    int locks() const { return _locks; }

    int read(char *buffer, unsigned int size, unsigned long long offset = 0)
    {
        return afp_bridge_read(_volume, "/file", helper_file(), buffer, size, offset);
    }

private:
    DSIReply answer(const DSIRequest &request)
    {
        _requests++;
        const uint8_t command = request.body.at(0);
        if (command == afpReadExt)
            return _answer;
        if (command == afpByteRangeLockExt)
            _locks++;
        if (command == afpOpenVol)
        {
            OpenVolumeReply reply = {};
            reply.bitmap = kFPVolAttributeBit | kFPVolSignatureBit;
            reply.attributes = kSupportsUTF8Names;
            reply.signature = AFP_VOL_FIXED;
            return {kFPNoErr, wire_bytes(reply)};
        }
        if (command == afpSetForkParms)
            _truncations++;
        if (command == afpGetFileDirParms)
        {
            FileParms parms = {};
            parms.file_bitmap = kFPCreateDateBit | kFPModDateBit;
            parms.created = 100;
            parms.modified = 200;
            return {kFPNoErr, wire_bytes(parms)};
        }
        if (command == afpGetVolParms)
            return volume_parms();
        // Nothing more to list.
        if (command == afpEnumerateExt2)
            return {kFPObjectNotFound, {}};
        if (command == afpOpenFork)
        {
            OpenForkReply reply = {};
            reply.fork_id = 7;
            return {kFPNoErr, wire_bytes(reply)};
        }
        // An accepted lock returns a 64-bit offset.
        return {kFPNoErr, ByteBuffer(8)};
    }

    // 20 TB and one block free of 32 TB.
    static DSIReply volume_parms()
    {
        VolumeParms parms = {};
        parms.bitmap = kFPVolExtBytesFreeBit | kFPVolExtBytesTotalBit | kFPVolBlockSizeBit;
        parms.free_high = 20U << 8;
        parms.free_low = 4096;
        parms.total_high = 32U << 8;
        parms.block_size = 4096;
        return {kFPNoErr, wire_bytes(parms)};
    }

    const DSIReply _answer;
    std::atomic<int> _requests{0};
    std::atomic<int> _truncations{0};
    std::atomic<int> _locks{0};
    AFPTestServer _server{[this](const DSIRequest &request) { return answer(request); }};
    afp_volume *_volume;
};

TEST_CASE("a read gives the bytes the server sent")
{
    BridgeServer server(kFPNoErr, "0123");
    char buffer[16];
    REQUIRE(server.read(buffer, sizeof(buffer)) == 4);
    CHECK(std::string(buffer, 4) == "0123");
}

TEST_CASE("the end of the file is 0 bytes")
{
    BridgeServer server(kFPEOFErr);
    char buffer[16];
    CHECK(server.read(buffer, sizeof(buffer)) == 0);
}

TEST_CASE("nothing read before the end is an error, not the end")
{
    BridgeServer server(kFPNoErr);
    char buffer[16];
    CHECK(server.read(buffer, sizeof(buffer)) == -EIO);
    CHECK(server.read(buffer, 0) == 0);
}

TEST_CASE("a path or a position the library cannot take never reaches the server")
{
    BridgeServer server(kFPNoErr);
    const std::string too_long = "/" + std::string(900, 'a');
    const struct
    {
        const char *path;
        int expected;
    } cases[] = {{nullptr, -EINVAL},
                 {"", -EINVAL},
                 {"no-slash", -EINVAL},
                 {too_long.c_str(), -ENAMETOOLONG}};
    for (const auto &refusal : cases)
    {
        CAPTURE(refusal.expected);
        afp_bridge_info info = {};
        afp_file_info *entries = nullptr;
        CHECK(afp_bridge_stat(server.volume(), refusal.path, &info) == refusal.expected);
        CHECK(afp_bridge_list(server.volume(), refusal.path, &entries) == refusal.expected);
        CHECK(afp_bridge_remove(server.volume(), refusal.path) == refusal.expected);
        CHECK(afp_bridge_rename(server.volume(), "/file", refusal.path) == refusal.expected);
        CHECK(afp_bridge_mkdir(server.volume(), refusal.path) == refusal.expected);
        CHECK(afp_bridge_rmdir(server.volume(), refusal.path) == refusal.expected);
    }
    char byte = 0;
    CHECK(server.read(&byte, 1, ULLONG_MAX - 1) == -EFBIG);
    CHECK(server.requests() == 0);
}

TEST_CASE("dates count from 1970")
{
    BridgeServer server(kFPNoErr);
    afp_bridge_info info = {};
    REQUIRE(afp_bridge_stat(server.volume(), "/file", &info) == 0);
    constexpr time_t YEAR_2000 = 946684800;
    CHECK(info.created == YEAR_2000 + 100);
    CHECK(info.modified == YEAR_2000 + 200);
}

TEST_CASE("the free space can be more bytes, and more blocks, than 32 bits hold")
{
    BridgeServer server(kFPNoErr);
    unsigned long long bytes = 0;
    REQUIRE(afp_bridge_free_space(server.volume(), &bytes) == 0);
    CHECK(bytes == (20ULL << 40) + 4096);
}

TEST_CASE("only opening a file to write it from the start empties it")
{
    const struct
    {
        int mode;
        int truncations;
    } cases[] = {{AFP_BRIDGE_READ, 0},
                 {AFP_BRIDGE_WRITE, 1},
                 {AFP_BRIDGE_APPEND, 0},
                 {AFP_BRIDGE_UPDATE, 0}};
    for (const auto &opening : cases)
    {
        CAPTURE(opening.mode);
        BridgeServer server(kFPNoErr);
        afp_file_info *file = nullptr;
        REQUIRE(afp_bridge_open(server.volume(), "/file", opening.mode, &file) == 0);
        CHECK(server.truncations() == opening.truncations);
        CHECK(afp_bridge_close(server.volume(), "/file", file) == 0);
    }
}

TEST_CASE("an attached volume is read without locks")
{
    BridgeServer server(kFPNoErr, "0123");
    REQUIRE(afp_bridge_attach(server.volume()) == 0);
    char buffer[16];
    REQUIRE(server.read(buffer, sizeof(buffer)) == 4);
    CHECK(server.locks() == 0);
}

TEST_CASE("a file cannot be listed")
{
    BridgeServer server(kFPNoErr);
    afp_file_info *entries = nullptr;
    CHECK(afp_bridge_list(server.volume(), "/file", &entries) == -ENOTDIR);
    CHECK(entries == nullptr);
}
