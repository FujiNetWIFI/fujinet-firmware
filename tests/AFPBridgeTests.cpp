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
        // Nothing more to list.
        if (command == afpEnumerateExt2)
            return {kFPObjectNotFound, {}};
        if (command == afpOpenFork)
        {
            OpenForkReply reply = {};
            reply.fork_id = 7;
            return {kFPNoErr, wire_bytes(reply)};
        }
        // An accepted lock returns a 64-bit offset.  Asked for a path's parameters, this
        // says that it is a file.
        return {kFPNoErr, ByteBuffer(8)};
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
        int is_dir = 0;
        unsigned long long size = 0;
        afp_file_info *entries = nullptr;
        CHECK(afp_bridge_stat(server.volume(), refusal.path, &is_dir, &size) ==
              refusal.expected);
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
