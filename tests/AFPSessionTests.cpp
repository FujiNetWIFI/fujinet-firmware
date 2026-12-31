#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include "AFPClient.h"
#include "AFPFakeBridge.h"
#include "AFPSession.h"

#include <cerrno>
#include <string>
#include <vector>

static success_is_true open_session(AFPSession &session, const char *user, const char *volume)
{
    return session.open("server", 0, user, "secret", volume);
}

TEST_CASE("opening a volume attaches it once and lists the server's volumes")
{
    fake.reset();
    AFPClient client;
    AFPSession session(client);
    REQUIRE(open_session(session, "alice", "Alpha").is_success());
    CHECK(session.volume() != nullptr);
    CHECK(session.error() == 0);
    CHECK(fake.attaches == 1);
    CHECK(session.volume_names() == std::vector<std::string>{"Alpha", "Beta"});
}

TEST_CASE("two users of one volume share one attachment, whichever closes first")
{
    fake.reset();
    AFPClient client;
    AFPSession first(client), second(client);
    REQUIRE(open_session(first, "alice", "Alpha").is_success());
    REQUIRE(open_session(second, "alice", "Alpha").is_success());
    CHECK(fake.attaches == 1);
    CHECK(first.volume() == second.volume());

    SUBCASE("the first one closes first")
    {
        first.close();
        CHECK(fake.detaches == 0);
        CHECK(first.volume() == nullptr);
        CHECK(second.volume() != nullptr);
        second.close();
    }
    SUBCASE("the second one closes first")
    {
        second.close();
        CHECK(fake.detaches == 0);
        CHECK(first.volume() != nullptr);
        first.close();
    }
    CHECK(fake.detaches == 1);
    CHECK(fake.logouts == 1);
}

TEST_CASE("the destructor closes")
{
    fake.reset();
    {
        AFPClient client;
        AFPSession session(client);
        REQUIRE(open_session(session, "alice", "Alpha").is_success());
    }
    CHECK(fake.detaches == 1);
}

TEST_CASE("opening again closes what was open")
{
    fake.reset();
    AFPClient client;
    AFPSession session(client);
    REQUIRE(open_session(session, "alice", "Alpha").is_success());
    REQUIRE(open_session(session, "alice", "Beta").is_success());
    CHECK(fake.attaches == 2);
    CHECK(fake.detaches == 1);
    session.close();
    CHECK(fake.detaches == 2);
}

TEST_CASE("two volumes on one login: the login outlives the first to close")
{
    fake.reset();
    AFPClient client;
    AFPSession first(client), second(client);
    REQUIRE(open_session(first, "alice", "Alpha").is_success());
    REQUIRE(open_session(second, "alice", "Beta").is_success());
    first.close();
    CHECK(fake.logouts == 0);
    second.close();
    CHECK(fake.logouts == 1);
}

TEST_CASE("different users get their own logins and attachments")
{
    fake.reset();
    AFPClient client;
    AFPSession first(client), second(client);
    REQUIRE(open_session(first, "alice", "Alpha").is_success());
    REQUIRE(open_session(second, "bob", "Alpha").is_success());
    CHECK(fake.attaches == 2);
    CHECK(first.volume() != second.volume());
}

TEST_CASE("an unknown volume fails and leaves no login behind")
{
    fake.reset();
    AFPClient client;
    AFPSession session(client);
    CHECK(open_session(session, "alice", "Nope").is_error());
    CHECK(session.error() == -ENOENT);
    CHECK(session.volume() == nullptr);
    CHECK(fake.attaches == 0);
    CHECK(fake.releases == 1);
    CHECK(fake.logouts == 1);
}

TEST_CASE("a refused attach fails and leaves no login behind")
{
    fake.reset();
    fake.fail_attach = true;
    AFPClient client;
    AFPSession session(client);
    CHECK(open_session(session, "alice", "Alpha").is_error());
    CHECK(session.error() == -EACCES);
    CHECK(session.volume() == nullptr);
    CHECK(fake.releases == 1);
    session.close();
    CHECK(fake.detaches == 0);
}

TEST_CASE("a failed login reports the bridge's error")
{
    fake.reset();
    fake.login_error = -ETIMEDOUT;
    AFPClient client;
    AFPSession session(client);
    CHECK(open_session(session, "alice", "Alpha").is_error());
    CHECK(session.error() == -ETIMEDOUT);
    CHECK(fake.attaches == 0);
    CHECK(fake.releases == 0);
}

TEST_CASE("a library that will not start is reported before any login")
{
    fake.reset();
    fake.fail_start = true;
    AFPClient client;
    AFPSession session(client);
    CHECK(open_session(session, "alice", "Alpha").is_error());
    CHECK(session.error() == -EIO);
    CHECK(fake.logins == 0);
}

TEST_CASE("no volume: lists the names and keeps nothing open")
{
    fake.reset();
    AFPClient client;
    AFPSession session(client);
    REQUIRE(open_session(session, "alice", "").is_success());
    CHECK(session.volume() == nullptr);
    CHECK(session.volume_names() == std::vector<std::string>{"Alpha", "Beta"});
    CHECK(fake.attaches == 0);
    CHECK(fake.releases == 1);
    CHECK(fake.logouts == 1);
}

TEST_CASE("listing names does not disturb a volume someone else has open")
{
    fake.reset();
    AFPClient client;
    AFPSession holder(client), lister(client);
    REQUIRE(open_session(holder, "alice", "Alpha").is_success());
    REQUIRE(open_session(lister, "alice", "").is_success());
    CHECK(fake.logouts == 0);
    CHECK(holder.volume() != nullptr);
}

TEST_CASE("when the server ends the session, holders see no volume and do not detach it")
{
    fake.reset();
    AFPClient client;
    AFPSession first(client), second(client);
    REQUIRE(open_session(first, "alice", "Alpha").is_success());
    REQUIRE(open_session(second, "alice", "Alpha").is_success());
    afp_volume *volume = first.volume();
    REQUIRE(volume != nullptr);

    // What the library does when the server closes the session.
    volume->attached = false;
    fake.gone(volume);

    CHECK(first.volume() == nullptr);
    CHECK(second.volume() == nullptr);
    first.close();
    second.close();
    CHECK(fake.detaches == 0);
}

TEST_CASE("an old holder is not confused by a new attachment at the same address")
{
    fake.reset();
    AFPClient client;
    AFPSession old_holder(client), new_holder(client);
    REQUIRE(open_session(old_holder, "alice", "Alpha").is_success());
    afp_volume *volume = old_holder.volume();
    volume->attached = false;
    fake.gone(volume);

    REQUIRE(open_session(new_holder, "alice", "Alpha").is_success());
    REQUIRE(new_holder.volume() == volume);

    CHECK(old_holder.volume() == nullptr);
    old_holder.close();
    CHECK(fake.detaches == 0);
    CHECK(new_holder.volume() == volume);
    new_holder.close();
    CHECK(fake.detaches == 1);
}
