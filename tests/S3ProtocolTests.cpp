#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include "S3.h"
#include "samlib.h"
#include "fnTcpClient.h"
#include "fnConfig.h"
#include "utils.h"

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

using Names = std::vector<std::string>;

std::string file(const std::string &key)
{
    return "<Contents><Key>" + key + "</Key><Size>1</Size></Contents>";
}

// The names in a RAW listing of a folder of the bucket, when the server answers xml.
Names listed(const std::string &xml, const std::string &folder = "")
{
    fake_http = FakeHttpServer();
    fake_http.response = xml;
    std::string rx, tx, sp;
    NetworkProtocolS3 s3(&rx, &tx, &sp);
    PeoplesUrlParser url("S3://key:secret@nas:9000/disks/" + folder);
    REQUIRE(s3.open(&url, ACCESS_MODE::DIRECTORY,
                    static_cast<NETPROTO_TRANS>(DIR_FORMAT::RAW)) == FUJI_ERROR::NONE);
    REQUIRE(s3.read(4096) == FUJI_ERROR::NONE);

    Names names;
    for (size_t start = 0, end; (end = rx.find_first_of("\r\n\x9b", start)) != std::string::npos;
         start = end + 1)
    {
        if (end > start)
            names.push_back(rx.substr(start, end - start));
    }
    return names;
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

TEST_CASE("numeric entities in a listed file name are decoded")
{
    Names names = listed(file("Bard&#39;s.atr") + file("&#34;Zork&#34;.atr") +
                         file("Tom&#x27;s.atr"));
    REQUIRE(names.size() == 3);
    CHECK(names[0] == "Bard's.atr");
    CHECK(names[1] == "\"Zork\".atr");
    CHECK(names[2] == "Tom's.atr");
}

TEST_CASE("a folder listed with a numeric entity shows its files")
{
    CHECK(listed(file("Bard&#39;s/Zork.atr"), "Bard's/") == Names{"Zork.atr"});
}

TEST_CASE("a folder listed with a named entity shows its files")
{
    CHECK(listed(file("Bard&apos;s/Zork.atr"), "Bard's/") == Names{"Zork.atr"});
}

TEST_CASE("numeric entities in a listed folder name are decoded")
{
    CHECK(listed("<CommonPrefixes><Prefix>Bard&#39;s/</Prefix></CommonPrefixes>") ==
          Names{"Bard's/"});
    CHECK(listed("<CommonPrefixes><Prefix>Bard&#39;s/Side B/</Prefix></CommonPrefixes>",
                 "Bard's/") == Names{"Side B/"});
}

TEST_CASE("listed names are decoded once and keep their UTF-8")
{
    CHECK(listed(file("&amp;&lt;&gt;&quot;&apos;.atr") + file("&amp;#39;.atr") +
                 file("Caf\xC3\xA9.atr")) ==
          Names{"&<>\"'.atr", "&#39;.atr", "Caf\xC3\xA9.atr"});
}

TEST_CASE("the short name of a file with an apostrophe opens it")
{
    fake_http = FakeHttpServer();
    fake_http.statuses = {404}; // no object has the short name
    fake_http.response = file("Bard&#39;s Tale.atr");
    std::string rx, tx, sp;
    NetworkProtocolS3 s3(&rx, &tx, &sp);
    PeoplesUrlParser url("S3://key:secret@nas:9000/disks/" + util_crunch("Bard's Tale.atr"));
    REQUIRE(s3.open(&url, ACCESS_MODE::READ, NETPROTO_TRANS::NONE) == FUJI_ERROR::NONE);
    CHECK(fake_http.requests.back().url.ends_with("/disks/Bard%27s%20Tale.atr"));
}
