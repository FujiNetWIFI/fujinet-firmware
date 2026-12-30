#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <cerrno>
#include <cstdint>
#include <cstring>
#include <string>

#include "AFPTestServer.h"

extern "C" {
#include "afp_protocol.h"

int helper_start(void);
int helper_login_error(const char *host, int port);
}

static const int loop_error = helper_start();

// Where each part of a server's information starts.
struct ServerInfoHeader
{
    u16be_t machine_type;
    u16be_t versions;
    u16be_t login_methods;
    u16be_t icon;
    u16be_t flags;
} __attribute__((packed));

// Follows the name of the server.
struct ServerInfoOffsets
{
    u16be_t signature;
    u16be_t addresses;
    u16be_t directory_names;
    u16be_t long_name;
} __attribute__((packed));

struct FakeServer
{
    int32_t status_result = kFPNoErr;
    int32_t login_result = kFPNoErr;
    std::string version = "AFP3.1";
    std::string login_method = "No User Authent";
};

static void add_pascal(ByteBuffer &data, const std::string &text)
{
    data.push_back(static_cast<uint8_t>(text.size()));
    data.insert(data.end(), text.begin(), text.end());
}

static ByteBuffer server_info(const FakeServer &server)
{
    ServerInfoHeader header = {};
    ServerInfoOffsets offsets = {};
    ByteBuffer data(sizeof(header));
    add_pascal(data, "A"); // One letter, as the offsets start at an even address.
    const size_t offsets_at = data.size();
    data.resize(offsets_at + sizeof(offsets));
    header.machine_type = static_cast<uint16_t>(data.size());
    add_pascal(data, "Fake");
    header.versions = static_cast<uint16_t>(data.size());
    data.push_back(1);
    add_pascal(data, server.version);
    header.login_methods = static_cast<uint16_t>(data.size());
    data.push_back(1);
    add_pascal(data, server.login_method);
    offsets.signature = static_cast<uint16_t>(data.size());
    data.resize(data.size() + 16);
    std::memcpy(data.data(), &header, sizeof(header));
    std::memcpy(data.data() + offsets_at, &offsets, sizeof(offsets));
    return data;
}

static DSIReply answer_request(const DSIRequest &request, const FakeServer &server)
{
    if (request.header.command == DSI_DSICommand) return {server.login_result, {}};
    if (request.header.command != DSI_DSIGetStatus) return {kFPNoErr, {}};
    if (server.status_result != kFPNoErr) return {server.status_result, {}};
    return {kFPNoErr, server_info(server)};
}

static int login_error(const FakeServer &server)
{
    AFPTestServer listener(
        [&](const DSIRequest &request) { return answer_request(request, server); });
    return helper_login_error("127.0.0.1", listener.port());
}

static int refused_login_error(int32_t result)
{
    FakeServer server;
    server.login_result = result;
    return login_error(server);
}

TEST_CASE("a name that does not resolve is an unreachable host")
{
    REQUIRE(loop_error == 0);
    CHECK(helper_login_error("no-such-host.invalid", 548) == EHOSTUNREACH);
}

TEST_CASE("a port nothing listens on is a refused connection")
{
    int port = 0;
    afp_sock_close(listen_on_loopback(port));
    CHECK(helper_login_error("127.0.0.1", port) == ECONNREFUSED);
}

TEST_CASE("a server that does not give its status is not a refused login")
{
    FakeServer server;
    server.status_result = kFPMiscErr;
    CHECK(login_error(server) == EIO);
}

TEST_CASE("a refused user or password is a denied access")
{
    CHECK(refused_login_error(kFPUserNotAuth) == EACCES);
    CHECK(refused_login_error(kFPParamErr) == EACCES);
    CHECK(refused_login_error(kFPPwdExpiredErr) == EACCES);
}

TEST_CASE("a server that takes no logins now is a refused connection")
{
    CHECK(refused_login_error(kFPNoServer) == ECONNREFUSED);
    CHECK(refused_login_error(kFPServerGoingDown) == ECONNREFUSED);
}

TEST_CASE("a server with no version or login method in common is an unsupported protocol")
{
    CHECK(refused_login_error(kFPBadUAM) == EPROTONOSUPPORT);

    FakeServer other_version;
    other_version.version = "AFP9.9";
    CHECK(login_error(other_version) == EPROTONOSUPPORT);

    FakeServer other_method;
    other_method.login_method = "Client Krb v2";
    CHECK(login_error(other_method) == EPROTONOSUPPORT);
}
