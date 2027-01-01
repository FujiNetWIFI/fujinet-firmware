#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <cerrno>
#include <cstdint>
#include <string>

#include "AFPServerInfo.h"
#include "AFPTestServer.h"

extern "C" {
#include "afp_protocol.h"

int helper_start(void);
int helper_login_error(const char *host, int port);
void helper_fail_allocation(int number);
int helper_allocation_failed(void);
}

static const int loop_error = helper_start();

struct FakeServer
{
    int32_t status_result = kFPNoErr;
    int32_t login_result = kFPNoErr;
    std::string version = "AFP3.1";
    std::string login_method = "No User Authent";
};

static DSIReply answer_request(const DSIRequest &request, const FakeServer &server)
{
    if (request.header.command == DSI_DSICommand) return {server.login_result, {}};
    if (request.header.command != DSI_DSIGetStatus) return {kFPNoErr, {}};
    if (server.status_result != kFPNoErr) return {server.status_result, {}};
    return {kFPNoErr, server_info(server.version, server.login_method)};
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

// Whether everything is freed shows only under LeakSanitizer.
TEST_CASE("running out of memory for a server is not a crash")
{
    // The server and its two buffers, for the status and again for the login.
    for (int number = 1; number <= 6; number++)
    {
        CAPTURE(number);
        helper_fail_allocation(number);
        CHECK(login_error(FakeServer()) == ENOMEM);
        CHECK(helper_allocation_failed());
        helper_fail_allocation(0);
    }
}
