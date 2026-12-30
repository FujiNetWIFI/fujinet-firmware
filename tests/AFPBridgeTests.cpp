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

// Answers every read the same way.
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

    int read(char *buffer, unsigned int size, unsigned long long offset = 0)
    {
        return afp_bridge_read(_volume, "/file", helper_file(), buffer, size, offset);
    }

private:
    DSIReply answer(const DSIRequest &request)
    {
        _requests++;
        if (request.body.at(0) == afpReadExt)
            return _answer;
        // An accepted lock returns a 64-bit offset.
        return {kFPNoErr, ByteBuffer(8)};
    }

    const DSIReply _answer;
    std::atomic<int> _requests{0};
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
