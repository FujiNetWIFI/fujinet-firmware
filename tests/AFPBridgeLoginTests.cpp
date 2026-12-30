#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <atomic>
#include <cerrno>
#include <cstdint>
#include <string>

#include "AFPBridge.h"
#include "AFPServerInfo.h"
#include "AFPTestServer.h"

extern "C"
{
#include "afp_protocol.h"
}

struct ServerParms
{
    u32be_t time;
    uint8_t volume_count;
} __attribute__((packed));

// Takes any user and password, and has no volumes.
class LoginServer
{
public:
    int port() const { return _server.port(); }
    int logins() const { return _logins; }

private:
    DSIReply answer(const DSIRequest &request)
    {
        if (request.header.command == DSI_DSIGetStatus)
            return {kFPNoErr, server_info("AFP3.1", "Cleartxt Passwrd")};
        if (request.header.command != DSI_DSICommand)
            return {kFPNoErr, {}};
        const uint8_t command = request.body.at(0);
        if (command == afpLogin || command == afp_LoginExt)
            _logins++;
        if (command == afpGetSrvrParms)
            return {kFPNoErr, wire_bytes(ServerParms{})};
        return {kFPNoErr, {}};
    }

    std::atomic<int> _logins{0};
    AFPTestServer _server{[this](const DSIRequest &request) { return answer(request); }};
};

static std::atomic<int> log_lines{0};

static void count_line(void *context, const char *)
{
    ++*static_cast<std::atomic<int> *>(context);
}

static void ignore_volume(void *, afp_volume *) {}

// The library starts once in the life of the program, so every case uses this one.
static afp_bridge *const bridge = afp_bridge_create(count_line, ignore_volume, &log_lines);

TEST_CASE("the library starts once, for one bridge")
{
    REQUIRE(bridge != nullptr);
    REQUIRE(afp_bridge_start(bridge) == 0);
    CHECK(afp_bridge_start(bridge) == 0);

    afp_bridge *second = afp_bridge_create(count_line, ignore_volume, nullptr);
    REQUIRE(second != nullptr);
    CHECK(afp_bridge_start(second) == -1);
    afp_bridge_destroy(second);
    CHECK(afp_bridge_start(bridge) == 0);
}

TEST_CASE("a login in use is shared with the same password and refused to another")
{
    REQUIRE(afp_bridge_start(bridge) == 0);
    LoginServer server;
    int error = 0;
    afp_server *login =
        afp_bridge_login("127.0.0.1", server.port(), "alice", "secret", &error);
    REQUIRE(login != nullptr);
    CHECK(afp_bridge_login("127.0.0.1", server.port(), "alice", "secret", &error) == login);

    CHECK(afp_bridge_login("127.0.0.1", server.port(), "alice", "wrong", &error) == nullptr);
    CHECK(error == -EACCES);
    CHECK(server.logins() == 1);

    afp_bridge_release(login);
}

// The final case, as it destroys the bridge.
TEST_CASE("the library's messages reach the bridge until it is destroyed")
{
    REQUIRE(afp_bridge_start(bridge) == 0);
    int port = 0;
    afp_sock_close(listen_on_loopback(port));
    int error = 0;
    log_lines = 0;
    CHECK(afp_bridge_login("127.0.0.1", port, "alice", "secret", &error) == nullptr);
    CHECK(error == -ECONNREFUSED);
    CHECK(log_lines > 0);

    afp_bridge_destroy(bridge);
    log_lines = 0;
    CHECK(afp_bridge_login("127.0.0.1", port, "alice", "secret", &error) == nullptr);
    CHECK(log_lines == 0);
}
