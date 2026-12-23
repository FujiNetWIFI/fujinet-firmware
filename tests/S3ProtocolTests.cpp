#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include "S3.h"
#include "samlib.h"
#include "fnTcpClient.h"
#include "fnConfig.h"

FakeHttpServer fake_http;

// TCP.cpp is linked only because Protocol.cpp casts to it; its harness wants this.
FakePeer fake_peer;

// utils.cpp's speech helper is never called here; the stub keeps SAM out of the link.
int sam(int argc, char **argv) { return 0; }

// No credentials in the [S3] section.
fnConfig Config;
fnConfig::fnConfig() {}

namespace
{

// Lists a bucket, with login and password as NET_USERNAME and NET_PASSWORD.
fujiError_t list(const std::string &spec, std::string login = "", std::string password = "")
{
    fake_http = FakeHttpServer();
    std::string rx, tx, sp;
    NetworkProtocolS3 s3(&rx, &tx, &sp);
    s3.login = &login;
    s3.password = &password;
    PeoplesUrlParser url(spec);
    return s3.open(&url, ACCESS_MODE::DIRECTORY, NETPROTO_TRANS::NONE);
}

bool signed_as(const std::string &access_key)
{
    REQUIRE(fake_http.requests.size() == 1);
    const std::string &auth = fake_http.requests[0].headers["Authorization"];
    return auth.find("Credential=" + access_key + "/") != std::string::npos;
}

} // namespace

TEST_CASE("NET_USERNAME signs the request when the URL has no user")
{
    CHECK(list("S3://nas:9000/disks/", "netkey", "netsecret") == FUJI_ERROR::NONE);
    CHECK(signed_as("netkey"));
}

TEST_CASE("the URL's credentials sign the request")
{
    REQUIRE(list("S3://urlkey:urlsecret@nas:9000/disks/") == FUJI_ERROR::NONE);
    CHECK(signed_as("urlkey"));
}

TEST_CASE("the URL's credentials win over NET_USERNAME")
{
    CHECK(list("S3://urlkey:urlsecret@nas:9000/disks/", "netkey", "netsecret") ==
          FUJI_ERROR::NONE);
    CHECK(signed_as("urlkey"));
}

TEST_CASE("the URL's access key is not paired with NET_PASSWORD")
{
    CHECK(list("S3://urlkey@nas:9000/disks/", "netkey", "netsecret") != FUJI_ERROR::NONE);
    CHECK(fake_http.requests.empty());
}
