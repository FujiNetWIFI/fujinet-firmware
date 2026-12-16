#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include "peoples_url_parser.h"
#include "samlib.h"

// utils.cpp's speech helper is never called here; the stub keeps SAM out of the link.
int sam(int argc, char **argv) { return 0; }

TEST_CASE("'?' and '#' start the query and fragment in path")
{
    PeoplesUrlParser p("HTTP://host/page.html?a=1#top");
    CHECK(p.path == "/page.html");
    CHECK(p.query == "a=1");
    CHECK(p.fragment == "top");
}

TEST_CASE("getFilePath keeps '#' and '?' in the file name")
{
    PeoplesUrlParser p("TNFS://host/dir/Disk #2.atr");
    CHECK(p.host == "host");
    CHECK(p.getFilePath() == "/dir/Disk #2.atr");

    PeoplesUrlParser q("SMB://user:pw@host:445/share/What?.txt");
    CHECK(q.user == "user");
    CHECK(q.port == "445");
    CHECK(q.getFilePath() == "/share/What?.txt");
}

TEST_CASE("an '@' in the path is not the end of a user name")
{
    PeoplesUrlParser p("TNFS://host/dir/game@1.atr");
    CHECK(p.host == "host");
    CHECK(p.user.empty());
    CHECK(p.getFilePath() == "/dir/game@1.atr");

    PeoplesUrlParser q("HTTPS://mastodon.social/@fujinet");
    CHECK(q.host == "mastodon.social");
    CHECK(q.path == "/@fujinet");
}

TEST_CASE("the user name ends at the last '@' of the authority")
{
    PeoplesUrlParser p("IMAPS://name@example.com:pw@host/INBOX");
    CHECK(p.user == "name@example.com");
    CHECK(p.password == "pw");
    CHECK(p.host == "host");

    CHECK(PeoplesUrlParser("SSH://u:p#1@host").password == "p#1");
    CHECK(PeoplesUrlParser("HTTP://u:p@host?mail=a@b.com").host == "host");
    CHECK(PeoplesUrlParser("HTTP://u:p@host#a@b").host == "host");
}

TEST_CASE("getFilePath decodes %XX escapes")
{
    CHECK(PeoplesUrlParser("TNFS://host/a%23b%20c.atr").getFilePath() == "/a#b c.atr");
    CHECK(PeoplesUrlParser("TNFS://host/a%2fb").getFilePath() == "/a/b");
    CHECK(PeoplesUrlParser("TNFS://host/a%23b").getFilePath(false) == "/a%23b");

    // Malformed or %00 escapes are left as they are.
    CHECK(PeoplesUrlParser("TNFS://host/100%").getFilePath() == "/100%");
    CHECK(PeoplesUrlParser("TNFS://host/a%zzb").getFilePath() == "/a%zzb");
    CHECK(PeoplesUrlParser("TNFS://host/a%00b").getFilePath() == "/a%00b");
}

TEST_CASE("getFilePath is canonical like path")
{
    CHECK(PeoplesUrlParser("TNFS://host/a/../b#1/./c.atr").getFilePath() == "/b#1/c.atr");
    CHECK(PeoplesUrlParser("TNFS://host/dir/").getFilePath() == "/dir/");
    CHECK(PeoplesUrlParser("TNFS://host").getFilePath() == "/");

    PeoplesUrlParser p("TNFS://host/dir/plain.atr");
    CHECK(p.getFilePath() == p.path);
}

TEST_CASE("root is what an absolute Nn:/path keeps of the prefix (#2211)")
{
    CHECK(PeoplesUrlParser("TNFS://host/a/").root() == "TNFS://host");
    CHECK(PeoplesUrlParser("SMB://u:pw@host:445/share/d/").root() == "SMB://u:pw@host:445");
    CHECK(PeoplesUrlParser("SD:/dir/").root() == "SD:");
    CHECK(PeoplesUrlParser("/a/").root() == "");
}

TEST_CASE("getPort is 0 for a missing, non-numeric or out of range port (#2594)")
{
    CHECK(PeoplesUrlParser("IMAPS://user:pass@host/").getPort() == 0);
    CHECK(PeoplesUrlParser("TCP://host:abc").getPort() == 0);
    CHECK(PeoplesUrlParser("TCP://host:99999999999").getPort() == 0);
    CHECK(PeoplesUrlParser("TCP://host:70000").getPort() == 0);
    CHECK(PeoplesUrlParser("TCP://host:-1").getPort() == 0);
    CHECK(PeoplesUrlParser("TCP://host:65535").getPort() == 65535);
    CHECK(PeoplesUrlParser("TCP://host:1").getPort() == 1);
    CHECK(PeoplesUrlParser("SMB://u:pw@host:445/share").getPort() == 445);
}
